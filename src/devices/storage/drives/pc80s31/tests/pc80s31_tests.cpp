// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/drives/pc80s31/pc80s31.h"

#include <catch2/catch_test_macros.hpp>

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
