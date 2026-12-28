// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The HG51B with small programs of our own.

#include "devices/cpu/hg51b/hg51b.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

using vitrine::devices::Hg51b;

namespace {

struct Bench {
  std::vector<std::uint8_t> rom = std::vector<std::uint8_t>(0x10000);
  std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(0x2000);
  Hg51b chip{rom, ram};

  // The program at 8000h of the first bank.
  explicit Bench(std::initializer_list<unsigned> program) {
    std::vector<std::uint8_t> table(Hg51b::kTableSize);
    table[3 * 5] = 0x56;
    table[3 * 5 + 1] = 0x34;
    table[3 * 5 + 2] = 0x12;
    REQUIRE(chip.load(table));
    std::size_t at = 0;
    for (const unsigned code : program) {
      rom[at++] = static_cast<std::uint8_t>(code);
      rom[at++] = static_cast<std::uint8_t>(code >> 8);
    }
    chip.power_on();
  }
  void set(unsigned number, std::initializer_list<unsigned> bytes) {
    for (const unsigned byte : bytes) {
      chip.console_write(number++, static_cast<std::uint8_t>(byte));
    }
  }
  unsigned get(unsigned number) { return chip.console_read(number, 0); }
  void start() {
    set(0x7F49, {0x00, 0x80, 0x00});
    set(0x7F4D, {0x00, 0x00, 0x00});
  }
  // One of the sixteen registers.
  unsigned general(unsigned number) {
    const unsigned at = 0x7F80 + number * 3;
    return get(at) | get(at + 1) << 8 | get(at + 2) << 16;
  }
};

} // namespace

TEST_CASE("HG51B: sums, a product and the table", "[hg51b]") {
  Bench bench({
      0x64FF, // A = FF
      0x8602, // A = (A << 8) + 2
      0xE060, // register 0
      0x9C03, // times 3
      0x6002,
      0xE061, // the product's lower half
      0x6051, // A = FFFFFF
      0x9C02,
      0x6001,
      0xE062, // -1 by 2: its upper half
      0x7405,
      0x6008,
      0xE063, // the table's fifth word
      0xFC00,
  });
  bench.start();
  CHECK((bench.get(0x7F5E) & 0x40) != 0);
  bench.chip.run(10'000);
  CHECK((bench.get(0x7F5E) & 0x40) == 0);
  CHECK(bench.general(0) == 0xFF02);
  CHECK(bench.general(1) == 0x2FD06);
  CHECK(bench.general(2) == 0xFFFFFF);
  CHECK(bench.general(3) == 0x123456);
  CHECK(bench.chip.interrupts());
  bench.set(0x7F51, {1});
  CHECK_FALSE(bench.chip.interrupts());
}

TEST_CASE("HG51B: a loop with a call, and the RAM in the chip", "[hg51b]") {
  Bench bench({
      0x6400,
      0xE060, // register 0 = 0
      0x2806, // the call
      0x5405,
      0x0C0A,
      0x0802, // until it is five
      0x6060,
      0x8401,
      0xE060,
      0x3C00, // what it calls: one more
      0xE00C,
      0xEC10,
      0xFC00, // to the RAM
  });
  bench.start();
  bench.chip.run(10'000);
  CHECK(bench.general(0) == 5);
  CHECK(bench.get(0x6010) == 5);
}

TEST_CASE("HG51B: a copy keeps the console from the ROM", "[hg51b]") {
  Bench bench({});
  bench.rom[0x100] = 0x99;
  bench.set(0x7F6A, {0x42});
  bench.set(0x7F40, {0x00, 0x81, 0x00, 0x10, 0x00, 0x20, 0x60, 0x00});
  CHECK(bench.chip.console_read(0x008100, 0x55) == 0x55);
  CHECK(bench.chip.console_read(0x00FFEA, 0x55) == 0x42);
  bench.chip.run(1000);
  CHECK(bench.chip.console_read(0x008100, 0x55) == 0x99);
  CHECK(bench.get(0x6020) == 0x99);
}
