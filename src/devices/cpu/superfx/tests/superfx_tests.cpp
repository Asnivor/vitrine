// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Super FX with small programs of our own.

#include "devices/cpu/superfx/superfx.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

using vitrine::devices::SuperFx;

namespace {

constexpr unsigned kStatus = 0x30;
constexpr unsigned kMode = 0x3A;
constexpr std::uint8_t kBothOurs = 0x18;

struct Bench {
  std::vector<std::uint8_t> rom = std::vector<std::uint8_t>(0x10000);
  std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(0x8000);
  SuperFx chip{rom, ram};

  explicit Bench(std::initializer_list<std::uint8_t> program) { std::ranges::copy(program, rom.begin()); }
  void set(unsigned number, unsigned value) {
    chip.write(number * 2, static_cast<std::uint8_t>(value));
    chip.write(number * 2 + 1, static_cast<std::uint8_t>(value >> 8));
  }
  unsigned get(unsigned number) {
    return chip.read(number * 2) | static_cast<unsigned>(chip.read(number * 2 + 1)) << 8;
  }
  // From the ROM's beginning until it stops.
  void run(std::uint8_t mode = kBothOurs) {
    chip.write(kMode, mode);
    set(15, 0x8000);
    chip.run(100'000);
    CHECK((chip.read(kStatus) & 0x20) == 0);
  }
};

} // namespace

TEST_CASE("Super FX: sums, products and the prefixes", "[superfx]") {
  // iwt r1,#1234 / iwt r2,#-3 / from r1 to r3 add r2 / with r1 mult r2 ... / stop
  Bench bench({0xF1, 0x34, 0x12, 0xF2, 0xFD, 0xFF, 0xB1, 0x13, 0x52, // r3 = 1231
               0xB1, 0x14, 0x3E, 0x65,                               // r4 = r1 - 5
               0xB1, 0x15, 0x82,                                     // r5 = 34h * -3
               0xF6, 0x00, 0x40, 0xB1, 0x17, 0x9F,                   // r7 = r1 * 4000h, the upper word
               0x21, 0x18,                                           // move r8,r1
               0x00, 0x01});
  bench.run();
  CHECK(bench.get(3) == 0x1231);
  CHECK(bench.get(4) == 0x122F);
  CHECK(bench.get(5) == 0xFF64);
  CHECK(bench.get(7) == 0x048D);
  CHECK(bench.get(8) == 0x1234);
  CHECK(bench.chip.interrupts());
  CHECK((bench.chip.read(0x31) & 0x80) != 0);
  CHECK_FALSE(bench.chip.interrupts());
}

TEST_CASE("Super FX: a loop in the cache, with the ROM's and the RAM's buffers", "[superfx]") {
  // Copies sixteen bytes: r1 where to, r14 from where, r12 how many.
  Bench bench({0xA1, 0x20, 0xFE, 0x00, 0x90, 0xAC, 0x10, 0x02, 0x2F, 0x1D, // cache / move r13,r15
               0xEF, 0xDE, 0x3D, 0x31, 0x3C, 0xD1,                         // getb / inc r14 / stb (r1) / loop / inc r1
               0x00, 0x01});
  for (std::size_t index = 0; index < 16; ++index) {
    bench.rom[0x1000 + index] = static_cast<std::uint8_t>(0xA0 + index);
  }
  bench.run();
  for (std::size_t index = 0; index < 16; ++index) {
    CHECK(bench.ram[0x20 + index] == 0xA0 + index);
  }
  CHECK(bench.get(1) == 0x30);
}

TEST_CASE("Super FX: dots in a character", "[superfx]") {
  // ibt r0,#6 / color / ibt r1,#8 / ibt r2,#1 / plot x3 / rpix / stop
  Bench bench({0xA0, 0x06, 0x4E, 0xA1, 0x08, 0xA2, 0x01, 0x4C, 0x4C, 0x4C, 0xA1, 0x09, 0x13, 0x3D, 0x4C, 0x00, 0x01});
  bench.run(kBothOurs | 1);                 // sixteen colours, 128 rows
  constexpr std::size_t kRow = 16 * 32 + 2; // the second column's first character, its second row
  CHECK(bench.ram[kRow] == 0x00);
  CHECK(bench.ram[kRow + 1] == 0xE0);
  CHECK(bench.ram[kRow + 16] == 0xE0);
  CHECK(bench.ram[kRow + 17] == 0x00);
  CHECK(bench.get(3) == 6);
}

TEST_CASE("Super FX: it waits while the console has the memory", "[superfx]") {
  // iwt r1,#1234 / sms (40h),r1 / stop
  Bench bench({0xF1, 0x34, 0x12, 0x3E, 0xA1, 0x20, 0x00, 0x01});
  bench.chip.write(kMode, 0x10);
  bench.set(15, 0x8000);
  bench.chip.run(10'000);
  CHECK((bench.chip.read(kStatus) & 0x20) != 0);
  CHECK(bench.ram[0x40] == 0);
  bench.chip.write(kMode, kBothOurs);
  bench.chip.run(1000);
  CHECK((bench.chip.read(kStatus) & 0x20) == 0);
  CHECK(bench.ram[0x40] == 0x34);
  CHECK(bench.ram[0x41] == 0x12);
}
