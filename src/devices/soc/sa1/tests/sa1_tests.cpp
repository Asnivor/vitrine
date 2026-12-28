// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The SA-1 with small programs of our own, and with the test in the console's place.

#include "devices/soc/sa1/sa1.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

using vitrine::devices::Sa1;

namespace {

constexpr std::uint32_t kElsewhere = 0x7E0000;

struct Bench {
  std::vector<std::uint8_t> rom = std::vector<std::uint8_t>(0x100000);
  std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(0x8000);
  Sa1 chip{rom, ram, false};

  // The program at 8000h of the first bank.
  explicit Bench(std::initializer_list<std::uint8_t> program) { std::ranges::copy(program, rom.begin()); }

  void set(unsigned number, std::initializer_list<unsigned> bytes) {
    for (const unsigned byte : bytes) {
      chip.console_write(number++, static_cast<std::uint8_t>(byte));
    }
  }
  void start() {
    set(0x2203, {0x00, 0x80, 0x00, 0x90, 0x00, 0xA0}); // the three vectors
    set(0x2229, {0xFF});
    set(0x2200, {0x00});
  }
  void run(int clocks) { chip.run(clocks, kElsewhere); }
  unsigned own(unsigned place) { return chip.console_read(0x3000 + place, 0); }
};

} // namespace

TEST_CASE("SA-1: it starts when the console lets it, and both talk", "[sa1]") {
  // lda #$FF / sta $222A / lda #$5A / sta $10 / lda #$87 / sta $2209 / stp
  Bench bench({0xA9, 0xFF, 0x8D, 0x2A, 0x22, 0xA9, 0x5A, 0x85, 0x10, 0xA9, 0x87, 0x8D, 0x09, 0x22, 0xDB});
  bench.run(1000);
  CHECK(bench.own(0x10) == 0);
  bench.set(0x2201, {0x80});
  bench.start();
  bench.run(1000);
  CHECK(bench.own(0x10) == 0x5A);
  CHECK(bench.chip.interrupts());
  CHECK(bench.chip.console_read(0x2300, 0) == 0x87);
  bench.set(0x2202, {0x80});
  CHECK_FALSE(bench.chip.interrupts());
}

TEST_CASE("SA-1: products, quotients and sums", "[sa1]") {
  // the operation, both numbers, and the result's five bytes to its own RAM
  Bench bench({0xA9, 0xFF, 0x8D, 0x2A, 0x22, 0x18, 0xFB, 0xC2, 0x30,                   // sixteen bits
               0xA9, 0x00, 0x00, 0x8D, 0x50, 0x22, 0xA9, 0x2E, 0xFB, 0x8D, 0x51, 0x22, // -1234
               0xA9, 0x4D, 0x00, 0x8D, 0x53, 0x22, 0xAD, 0x06, 0x23, 0x85, 0x10, 0xAD, 0x08, 0x23, 0x85, 0x12, // by 77
               0xA9, 0x01, 0x00, 0x8D, 0x50, 0x22, 0xA9, 0x2E, 0xFB, 0x8D, 0x51, 0x22, 0xA9, 0x4D, 0x00, 0x8D,
               0x53, 0x22, 0xAD, 0x06, 0x23, 0x85, 0x14, 0xAD, 0x08, 0x23, 0x85, 0x16, // divided
               0xDB});
  bench.start();
  bench.run(3000);
  CHECK(bench.own(0x10) == 0xD6);
  CHECK(bench.own(0x11) == 0x8C);
  CHECK(bench.own(0x12) == 0xFE);
  CHECK(bench.own(0x13) == 0xFF);
  CHECK((bench.own(0x14) | bench.own(0x15) << 8) == 0xFFEF); // -17, and the rest isn't negative
  CHECK((bench.own(0x16) | bench.own(0x17) << 8) == 75);
}

TEST_CASE("SA-1: it waits for a memory that the console uses", "[sa1]") {
  const auto count = [](std::uint32_t console) {
    // lda #$FF / sta $222A / here: inc $10 / bra here
    Bench bench({0xA9, 0xFF, 0x8D, 0x2A, 0x22, 0xE6, 0x10, 0x80, 0xFC});
    bench.start();
    bench.chip.run(2000, console);
    return bench.own(0x10);
  };
  const unsigned free = count(kElsewhere);
  CHECK(free > 80);
  CHECK(count(0x008000) < free);
  CHECK(count(0x003000) < free);
  CHECK(count(0x400000) == free);
}

TEST_CASE("SA-1: the ROM's blocks and the RAM's protection", "[sa1]") {
  Bench bench({});
  bench.rom[0x12345] = 0x77;
  CHECK(bench.chip.console_read(0x02A345, 0) == 0x77);
  CHECK(bench.chip.console_read(0xC12345, 0) == 0x77);
  bench.set(0x2224, {1});
  bench.chip.console_write(0x006010, 0x11); // protected
  CHECK(bench.ram[0x2010] == 0);
  bench.set(0x2226, {0x80});
  bench.chip.console_write(0x006010, 0x11);
  CHECK(bench.ram[0x2010] == 0x11);
  CHECK(bench.chip.console_read(0x402010, 0) == 0x11);
}

TEST_CASE("SA-1: a bitmap comes out as characters while the console copies", "[sa1]") {
  // lda #$FF / sta $222A / lda #$B0 / sta $2230 / stz $2231.. / sta $2235, $2236 / stp
  Bench bench({0xA9, 0xFF, 0x8D, 0x2A, 0x22, 0xA9, 0xB0, 0x8D, 0x30, 0x22, 0xDB});
  bench.start();
  bench.run(1000);
  bench.set(0x2201, {0x20});
  bench.set(0x2231,
            {0x01 | 1 << 2, 0x00, 0x00, 0x40}); // sixteen colours, two characters wide, from the RAM's beginning
  bench.ram[0] = 0x21;                          // the first dots are 1 and 2, and the second character's 4 and 8
  bench.ram[4] = 0x84;
  bench.set(0x2235, {0x00, 0x01});
  CHECK(bench.chip.interrupts());
  CHECK(bench.chip.console_read(0x400000, 0) == 0x80);
  CHECK(bench.chip.console_read(0x400001, 0) == 0x40);
  CHECK(bench.chip.console_read(0x400010, 0) == 0x00);
  CHECK(bench.chip.console_read(0x400020, 0) == 0x00);
  CHECK(bench.chip.console_read(0x400030, 0) == 0x80);
  CHECK(bench.chip.console_read(0x400031, 0) == 0x40);
  bench.set(0x2231, {0x80});
  CHECK(bench.chip.console_read(0x400000, 0) == 0x21);
}
