// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/upd1771/upd1771.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

using vitrine::devices::Upd1771;

namespace {

// Words at their addresses.
Upd1771 chip_with(const std::vector<std::pair<std::size_t, std::vector<int>>>& program) {
  std::array<std::uint8_t, Upd1771::kRomSize> rom{};
  for (const auto& [address, words] : program) {
    std::size_t at = 2 * address;
    for (const int word : words) {
      rom[at++] = static_cast<std::uint8_t>(word & 0xFF);
      rom[at++] = static_cast<std::uint8_t>(word >> 8);
    }
  }
  Upd1771 chip;
  chip.load(rom);
  return chip;
}
void run(Upd1771& chip, int steps) {
  for (int step = 0; step < steps; ++step) {
    chip.step();
  }
}

} // namespace

TEST_CASE("uPD1771: port A to port B, and a skip", "[upd1771]") {
  Upd1771 chip = chip_with({{0,
                             {0x0401,     // IN PA
                              0x8042,     // ADI A,42
                              0x0004,     // OUT PB
                              0x9E99,     // skips if A is 99
                              0x6000,     // JMP 0
                              0x3477,     // MVI A,77
                              0x0004}}}); // OUT PB
  chip.write_port_a(0x10);
  run(chip, 5);
  CHECK(chip.port_b() == 0x52);
  CHECK(chip.pc() == 0);
  chip.write_port_a(0x57);
  run(chip, 7);
  CHECK(chip.port_b() == 0x77);
}

TEST_CASE("uPD1771: the timer's interrupt comes once in N instructions and gives A back", "[upd1771]") {
  Upd1771 chip = chip_with(
      {{0, {0x2102, 0x3440, 0x0201, 0x3400, 0x6004}}, {0x2C, {0xE011, 0x3499, 0x090F}}}); // ADI R1,1; MVI A,99; RETI
  run(chip, 5);
  run(chip, 64 * 10);
  CHECK(chip.ram()[1] >= 9);
  CHECK(chip.ram()[1] <= 11);
}

TEST_CASE("uPD1771: a sample of the wave by its loudness, with its sign", "[upd1771]") {
  const std::vector<int> play = {
      0x4260, 0x4300, 0x4461, 0x4500, 0x4600, // R2 to R6: the wave at byte 60, loudness at 61
      0x1822, 0x1844, 0x3400,                 // TBL0 X,(R2); TBL0 Y,(R4); MVI A,0
      0x050C, 0x050C, 0x050C, 0x050C, 0x050C, // MUL2
      0x1469, 0x0502};                        // MIX R6; OUT DA
  const auto level = [&play](int wave) {
    Upd1771 chip = chip_with({{0, play}, {0x30, {wave | 0x1000}}}); // half as loud
    run(chip, static_cast<int>(play.size()) + 2);                   // the two that read the ROM take twice as long
    return chip.output();
  };
  CHECK(level(0x40) == 32);
  CHECK(level(0xC0) == -31);
}

TEST_CASE("uPD1771: it stands still in reset and begins again after it", "[upd1771]") {
  Upd1771 chip = chip_with({{0, {0x3455, 0x0004, 0x6002}}});
  run(chip, 4);
  CHECK(chip.port_b() == 0x55);
  chip.hold_reset(true);
  run(chip, 4);
  CHECK(chip.port_b() == 0);
  chip.hold_reset(false);
  run(chip, 4);
  CHECK(chip.port_b() == 0x55);
}
