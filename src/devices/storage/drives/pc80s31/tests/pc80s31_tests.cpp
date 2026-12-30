// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/drives/pc80s31/pc80s31.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <vector>

TEST_CASE("PC-80S31 Z80 echoes data over crossed 8255 ports", "[pc88][pc80s31]") {
  vitrine::devices::Pc80s31 unit;
  std::array<std::uint8_t, 2048> rom{0x3E, 0x91, 0xD3, 0xFF, // A in, B out
                                     0xDB, 0xFC, 0xD3, 0xFD, // echo
                                     0x3E, 0xA0, 0xD3, 0xFE, 0x76};
  unit.install(rom);
  unit.write(3, 0x91);
  unit.write(1, 0x56);
  for (int cycle = 0; cycle < 100; ++cycle) {
    unit.clock();
  }
  CHECK(unit.read(0) == 0x56);
  CHECK((unit.read(2) & 15) == 10);
}

TEST_CASE("PC-80S31 reset returns zeroed crossed PPI inputs", "[pc88][pc80s31]") {
  vitrine::devices::Pc80s31 unit;
  std::array<std::uint8_t, 2048> rom{};
  rom.fill(0x76); // HALT
  unit.install(rom);

  // The 8255 starts with every port as an input. The reset crossed cable has no peer
  // output, so A, B and C all read the cable's zeroed data and handshake fields.
  CHECK(unit.read(0) == 0);
  CHECK(unit.read(1) == 0);
  CHECK(unit.read(2) == 0);

  unit.reset();
  CHECK(unit.read(0) == 0);
  CHECK(unit.read(1) == 0);
  CHECK(unit.read(2) == 0);
  unit.write(3, 0x80); // D7 mode set, A/B/CL/CU all outputs
  unit.write(0, 0x34);
  unit.write(1, 0x56);
  unit.write(2, 0x78);
  CHECK(unit.read(0) == 0x34);
  CHECK(unit.read(1) == 0x56);
  CHECK(unit.read(2) == 0x78);
}

TEST_CASE("PC-80S31 mode port sets drive RPM without high data rate", "[pc88][pc80s31]") {
  vitrine::devices::Pc80s31 unit;
  std::array<std::uint8_t, 8192> rom{};
  rom.fill(0x76); // HALT
  rom[0] = 0x3E;  // LD A,0x21
  rom[1] = 0x21;
  rom[2] = 0xD3; // OUT (0xF4),A
  rom[3] = 0xF4;
  rom[4] = 0x76;
  unit.install(rom);

  for (int cycle = 0; cycle < 100; ++cycle) {
    unit.clock();
  }

  // D0 sets drive 0 to 360 rpm. D1 leaves drive 1 at 300 rpm.
  // D5 is clear, so the FDC stays at the 300 rpm data rate.
  CHECK(unit.drives_[0].profile().rpm == 360);
  CHECK(unit.drives_[1].profile().rpm == 300);
}

TEST_CASE("PC-80S31 motor port switches both 5.25 inch motors", "[pc88][pc80s31]") {
  vitrine::devices::Pc80s31 unit;
  std::array<std::uint8_t, 8192> rom{};
  rom.fill(0x76); // HALT
  rom[0] = 0x3E;  // LD A,0x05
  rom[1] = 0x05;
  rom[2] = 0xD3; // OUT (0xF8),A
  rom[3] = 0xF8;
  rom[4] = 0x76;
  unit.install(rom);

  for (int cycle = 0; cycle < 100; ++cycle) {
    unit.clock();
  }

  // D0 selects drive 0 and D1 selects drive 1. D2 is high in 0x05, but it is not
  // a motor bit, so the value enables only drive 0.
  CHECK(unit.drives_[0].motor_on);
  CHECK_FALSE(unit.drives_[1].motor_on);
}

TEST_CASE("PC-80S31 savestate continues a split disk operation alike", "[pc88][pc80s31]") {
  std::array<std::uint8_t, 8192> rom{};
  rom.fill(0x76); // HALT
  rom[0] = 0x3E;  // LD A,0
  rom[1] = 0;
  rom[2] = 0xD3; // OUT (0xF8),A
  rom[3] = 0xF8;
  rom[4] = 0x3C; // INC A
  rom[5] = 0xD3; // OUT (0xF8),A
  rom[6] = 0xF8;
  rom[7] = 0xC3; // JP 0
  rom[8] = 0;
  rom[9] = 0;

  vitrine::devices::Pc80s31 first;
  vitrine::devices::Pc80s31 second;
  first.install(rom);
  second.install(rom);
  for (int cycle = 0; cycle < 20; ++cycle) {
    first.clock();
  }

  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  first.sync_state(writer);

  auto reader = vitrine::emu::StateArchive::reader(saved);
  second.sync_state(reader);

  for (int cycle = 0; cycle < 400; ++cycle) {
    first.clock();
    second.clock();
  }

  CHECK(second.drives_[0].motor_on == first.drives_[0].motor_on);
  CHECK(second.drives_[1].motor_on == first.drives_[1].motor_on);
  CHECK(second.active() == first.active());
}
