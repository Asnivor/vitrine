// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/dl1416/dl1416.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>

namespace {

using vitrine::devices::Dl1416;

// A write as the AIM 65 does it: the lines set, the write pulse, the lines let go.
void write(Dl1416& display, std::uint8_t address, std::uint8_t data, bool cursor_line = true) {
  display.set_pins(address, data, false, true, cursor_line);
  display.set_pins(address, data, false, false, cursor_line);
  display.set_pins(address, data, false, true, cursor_line);
}

} // namespace

TEST_CASE("DL1416: four characters, the first address at the right", "[dl1416]") {
  Dl1416 display;
  for (std::size_t character = 0; character < Dl1416::kCharacters; ++character) {
    CHECK(display.segments(character) == 0);
  }
  write(display, 3, 'A');
  write(display, 0, '8');
  CHECK(display.code(0) == 'A');
  CHECK(display.code(3) == '8');
  CHECK(display.segments(0) == 0x03CF); // everything but the bottom and the middle uprights
  CHECK(display.segments(1) == 0);
  CHECK(display.segments(0) != display.segments(3));
}

TEST_CASE("DL1416: writes need the select line, and what can't be shown is dark", "[dl1416]") {
  Dl1416 display;
  write(display, 0, 'X');
  display.set_pins(0, 'Y', true, false, true); // not selected
  display.set_pins(0, 'Y', true, true, true);
  CHECK(display.code(3) == 'X');
  write(display, 0, 0x05);
  CHECK(display.segments(3) == 0);
  write(display, 0, 'a'); // there are no small letters
  CHECK(display.segments(3) == 0);
}

TEST_CASE("DL1416: a cursor lights every segment and leaves the character", "[dl1416]") {
  Dl1416 display;
  write(display, 1, 'Q');
  const auto letter = display.segments(2);
  write(display, 0, 0x02, false);
  CHECK(display.segments(2) == 0xFFFF);
  CHECK(display.code(2) == 'Q');
  write(display, 0, 0x00, false);
  CHECK(display.segments(2) == letter);
}
