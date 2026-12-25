// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/mac_pmu/mac_pmu.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr std::uint64_t kClock = 1000000;
constexpr std::size_t kPasses = 0x40; // where the programs below count

// A program of our own at the start of the ROM, which the reset vector points to.
std::vector<std::uint8_t> rom_with(std::initializer_list<std::uint8_t> program) {
  std::vector<std::uint8_t> rom(MacPmu::kRomSize, 0xea); // NOP
  std::ranges::copy(program, rom.begin());
  rom[MacPmu::kRomSize - 2] = 0x00;
  rom[MacPmu::kRomSize - 1] = 0xe8;
  return rom;
}

} // namespace

TEST_CASE("Mac PMU: a pulse on the stop line holds the clock until the next tick", "[mac_pmu]") {
  MacPmu pmu(kClock, rom_with({
                         0x3c,
                         0x04,
                         0xe3, // LDM #$04, status direction
                         0xe6,
                         0x40, // loop: INC $40
                         0x5f,
                         0xe2, // CLB 2, status
                         0x4f,
                         0xe2, // SEB 2, status
                         0x80,
                         0xf8, // BRA loop
                     }));
  pmu.power_on(0);
  pmu.run_to(kClock);
  CHECK(pmu.ram()[kPasses] == 1);
  for (int tick = 1; tick <= 5; ++tick) {
    pmu.tick();
    pmu.run_to(kClock + static_cast<std::uint64_t>(tick) * 16625);
    CHECK(pmu.ram()[kPasses] == 1 + tick);
  }
}

TEST_CASE("Mac PMU: the time is set when the program switches the computer on, and only then", "[mac_pmu]") {
  MacPmu pmu(kClock, rom_with({
                         0x3c,
                         0x80,
                         0xe0, // LDM #$80, power
                         0x3c,
                         0x80,
                         0xe1, // LDM #$80, power direction
                         0x3c,
                         0x00,
                         0x28, // LDM #$00, $28: as the real one clears its memory first
                         0x1f,
                         0xe0, // CLB 0, power: another line
                         0xe6,
                         0x40, // INC $40
                         0xff,
                         0xe0, // CLB 7, power
                         0x80,
                         0xfe, // BRA here
                     }));
  constexpr std::uint32_t kTime = 0x9a528224;
  pmu.set_seconds(kTime);
  pmu.power_on(0);
  CHECK(pmu.seconds() != kTime);
  pmu.run_to(kClock);
  CHECK(pmu.ram()[kPasses] == 1);
  CHECK(pmu.seconds() == kTime);
}

} // namespace vitrine::devices
