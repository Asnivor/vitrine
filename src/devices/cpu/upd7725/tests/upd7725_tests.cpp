// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// NEC's uPD7725 with small programs of our own.

#include "devices/cpu/upd7725/upd7725.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

using vitrine::devices::Upd7725;

namespace {

enum Register : std::uint8_t { kNone, kA, kB, kTr, kDp, kRp, kDr, kSr, kK = 10, kKlr = 11, kL = 13, kMem = 15 };
enum Source : std::uint8_t { kFromA = 1, kFromB = 2, kFromRom = 6, kFromSgn = 7, kFromDr = 8, kFromMem = 15 };
enum Operand : std::uint8_t { kRam, kBus, kHigh, kLow };

constexpr std::uint32_t ld(Register to, unsigned value) { return 3U << 22 | value << 6 | to; }
constexpr std::uint32_t op(unsigned operation, Operand with, bool b, unsigned from, Register to) {
  return std::uint32_t{with} << 20 | operation << 16 | (b ? 1U : 0U) << 15 | from << 4 | to;
}
constexpr std::uint32_t jump(unsigned branch, unsigned to) { return 2U << 22 | branch << 13 | to << 2; }
constexpr unsigned kAdd = 5;
constexpr unsigned kOr = 1;
constexpr unsigned kJrqm = 0x0BE;
constexpr unsigned kJmp = 0x100;
constexpr unsigned kCall = 0x140;

struct Bench {
  Upd7725 chip{Upd7725::Kind::Upd7725};
  explicit Bench(const std::vector<std::uint32_t>& program, const std::vector<std::uint16_t>& tables = {}) {
    chip.load(program, tables);
  }
  unsigned word() {
    const unsigned low = chip.read_data();
    return low | static_cast<unsigned>(chip.read_data()) << 8;
  }
};

} // namespace

TEST_CASE("uPD7725: a product and a sum come out at the port", "[upd7725]") {
  Bench bench({ld(kK, 0x4000), ld(kL, 0xC000), op(kOr, kHigh, false, 0, kNone), op(kAdd, kBus, false, kFromA, kNone),
               op(0, kRam, false, kFromA, kDr), jump(kJrqm, 5), jump(kJmp, 6)});
  bench.chip.run(6);
  CHECK((bench.chip.status() & 0x80) != 0);
  CHECK(bench.word() == 0xC000); // a half by minus a half, twice
  CHECK((bench.chip.status() & 0x80) == 0);
}

TEST_CASE("uPD7725: the port's bytes, sixteen bits or eight", "[upd7725]") {
  Bench bench({ld(kDr, 0), jump(kJrqm, 1), op(0, kRam, false, kFromDr, kMem), jump(kJrqm, 3), ld(kSr, 0x0400),
               ld(kDr, 0x1234), jump(kJrqm, 6), jump(kJmp, 7)});
  bench.chip.run(5);
  bench.chip.write_data(0x78);
  CHECK((bench.chip.status() & 0x90) == 0x90); // the first byte only
  bench.chip.write_data(0x56);
  CHECK((bench.chip.status() & 0x90) == 0);
  bench.chip.run(3);
  CHECK(bench.chip.ram()[0] == 0x5678);
  CHECK(bench.word() == 0x5678); // which it still has
  bench.chip.run(5);
  CHECK(bench.chip.read_data() == 0x34);
  CHECK((bench.chip.status() & 0x80) == 0);
}

TEST_CASE("uPD7725: overflow is remembered over several sums", "[upd7725]") {
  // 7000h + 7000h is too large; the register of the sign then has the largest number
  Bench bench({ld(kA, 0x7000), op(kAdd, kBus, false, kFromA, kNone), op(0, kRam, false, kFromSgn, kDr)});
  bench.chip.run(3);
  CHECK(bench.word() == 0x7FFF);
  // and back again: 7000h + 7000h - 7000h, in two sums
  Bench back({ld(kA, 0x7000), ld(kTr, 0x9000), op(kAdd, kBus, false, kFromA, kNone), op(kAdd, kBus, false, 3, kNone),
              op(0, kRam, false, kFromA, kDr)});
  back.chip.run(5);
  CHECK(back.word() == 0x7000);
}

TEST_CASE("uPD7725: a call, the tables and the pointers", "[upd7725]") {
  const std::vector<std::uint32_t> program = {
      ld(kDp, 0x0F),
      ld(kRp, 2),
      jump(kCall, 5),
      op(0, kRam, false, kFromB, kDr),
      jump(kJmp, 4),
      op(0, kRam, false, kFromRom, kMem) | 1U << 13 | 1U << 8, // the pointers go on
      (op(0, kRam, false, kFromRom, kMem) | 1U << 9),          // and to the next row
      op(kOr, kRam, true, 0, kNone) | 1U << 22,                // ret, with nothing to see at 10h
  };
  Bench bench(program, {0x1111, 0x2222, 0x3333});
  bench.chip.run(7);
  CHECK(bench.chip.ram()[0x0F] == 0x3333);
  CHECK(bench.chip.ram()[0x00] == 0x2222);
  CHECK(bench.word() == 0x0000);
}

TEST_CASE("uPD7725: both forms of its ROM", "[upd7725]") {
  constexpr std::size_t kInstructions = 0x800;
  std::vector<std::uint8_t> wide(kInstructions * 4 + 0x800);
  std::vector<std::uint8_t> packed(kInstructions * 3 + 0x800);
  const std::array<std::uint32_t, 2> program = {ld(kDr, 0xABCD), jump(kJmp, 1)};
  for (std::size_t index = 0; index < program.size(); ++index) {
    for (std::size_t byte = 0; byte < 3; ++byte) {
      wide[index * 4 + byte] = static_cast<std::uint8_t>(program[index] >> (16 - byte * 8));
      packed[index * 3 + byte] = static_cast<std::uint8_t>(program[index] >> (byte * 8));
    }
  }
  for (const auto& image : {wide, packed}) {
    Upd7725 chip(Upd7725::Kind::Upd7725);
    REQUIRE(chip.load(image));
    chip.run(2);
    CHECK(chip.read_data() == 0xCD);
    CHECK(chip.read_data() == 0xAB);
  }
  Upd7725 chip(Upd7725::Kind::Upd7725);
  CHECK_FALSE(chip.load(std::vector<std::uint8_t>(100)));
}
