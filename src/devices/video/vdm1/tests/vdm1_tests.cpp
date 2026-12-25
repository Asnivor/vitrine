// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/vdm1/vdm1.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <vector>

namespace {

using vitrine::devices::Vdm1;

// Each character's nine lines are its own code.
std::vector<std::uint8_t> code_font() {
  std::vector<std::uint8_t> font(Vdm1::kFontSize);
  for (std::size_t at = 0; at < font.size(); ++at) {
    font[at] = at % 16 < 9 ? static_cast<std::uint8_t>(at / 16) : std::uint8_t{0};
  }
  return font;
}

int pattern(const Vdm1& display, int line, int column) {
  std::array<std::uint32_t, Vdm1::kWidth> out{};
  display.draw_line(line, 1, 0, out.data());
  int bits = 0;
  for (int dot = 0; dot < Vdm1::kCellWidth; ++dot) {
    bits = bits * 2 + static_cast<int>(out[static_cast<std::size_t>(column * Vdm1::kCellWidth + dot)]);
  }
  return bits;
}

} // namespace

TEST_CASE("VDM-1: characters are nine lines high, one line down, and tails three lower", "[vdm1]") {
  Vdm1 display;
  display.set_font(code_font());
  display.write(0, 'A');
  display.write(1, 'g');
  CHECK(pattern(display, 0, 0) == 0);
  CHECK(pattern(display, 1, 0) == 'A');
  CHECK(pattern(display, 9, 0) == 'A');
  CHECK(pattern(display, 10, 0) == 0);
  CHECK(pattern(display, 3, 1) == 0);
  CHECK(pattern(display, 4, 1) == 'g');
  CHECK(pattern(display, 12, 1) == 'g');
}

TEST_CASE("VDM-1: the scroll port moves the text round and darkens the top", "[vdm1]") {
  Vdm1 display;
  display.set_font(code_font());
  display.write(0, 'A');
  display.write(64, 'B');
  display.write_scroll(0x01);
  CHECK(pattern(display, 1, 0) == 'B');
  CHECK(pattern(display, 15 * 13 + 1, 0) == 'A');
  display.write_scroll(0x10);
  CHECK(pattern(display, 1, 0) == 0);
  CHECK(pattern(display, 14, 0) == 'B');
}

TEST_CASE("VDM-1: the switches: cursor, control characters, polarity", "[vdm1]") {
  Vdm1 display;
  display.set_font(code_font());
  display.write(0, 0x80 | 'A');
  display.write(1, 0x05);
  display.set_switches({Vdm1::Cursor::Solid, false, false});
  CHECK(pattern(display, 1, 0) == (0x1FF ^ 'A'));
  CHECK(pattern(display, 1, 1) == 5);
  display.set_switches({Vdm1::Cursor::None, true, false});
  CHECK(pattern(display, 1, 0) == 'A');
  CHECK(pattern(display, 1, 1) == 0);
  display.set_switches({Vdm1::Cursor::None, true, true});
  CHECK(pattern(display, 1, 1) == 0x1FF);

  display.set_switches({Vdm1::Cursor::Blinking, false, false});
  int lit = 0;
  for (int frame = 0; frame < 64; ++frame) {
    lit += pattern(display, 0, 0) != 0 ? 1 : 0;
    display.frame();
  }
  CHECK(lit == 32);
}
