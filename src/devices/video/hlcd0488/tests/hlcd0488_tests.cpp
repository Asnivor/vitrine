// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/hlcd0488/hlcd0488.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using vitrine::devices::Hlcd0488;

namespace {
void send(Hlcd0488& chip, std::uint8_t nibble) {
  chip.set(nibble, false, false);
  chip.set(nibble, false, true);
}
} // namespace

TEST_CASE("HLCD 0488: eight nibbles go to the glass with the pulse", "[hlcd0488]") {
  Hlcd0488 chip;
  chip.set(0, true, true); // the counter back to the first
  for (const int nibble : {0x8, 0x0, 0x0, 0x1, 0xA, 0xB, 0xC, 0xD}) {
    send(chip, static_cast<std::uint8_t>(nibble));
  }
  CHECK(chip.rows() == 0); // not yet
  chip.set(0, true, true);
  CHECK(chip.rows() == 0x8001);
  CHECK(chip.columns() == 0xABCD);

  SECTION("a ninth goes into the first again") {
    for (int nibble = 0; nibble < 9; ++nibble) {
      send(chip, static_cast<std::uint8_t>(nibble));
    }
    chip.set(0, true, true);
    CHECK(chip.rows() == 0x8123);
    CHECK(chip.columns() == 0x4567);
  }
  SECTION("nothing changes on the glass between the pulses") {
    send(chip, 0xF);
    CHECK(chip.rows() == 0x8001);
  }
}
