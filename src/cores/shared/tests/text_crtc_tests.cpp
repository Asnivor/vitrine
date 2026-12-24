// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/text_crtc.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::cores::TextCrtc;

TEST_CASE("TextCrtc: a frame's size and display time come from the registers", "[text_crtc]") {
  TextCrtc crtc;
  CHECK(crtc.frame_lines() == 1); // (never none, so that a time can be divided by it)
  crtc.load({119, 80, 97, 6, 27, 12, 24, 26, 0, 8, 0x20, 0, 2, 0x80, 0, 0});
  CHECK(crtc.line_length() == 120);
  CHECK(crtc.frame_lines() == 264);
  CHECK(crtc.start() == 0x280);
  CHECK(crtc.sync_line() == 234);
  CHECK(crtc.display_left(0) == 80);
  CHECK(crtc.display_left(120 * 215 + 79) == 1);
  CHECK_FALSE(crtc.displaying(80));
  CHECK_FALSE(crtc.displaying(120 * 216));
}

TEST_CASE("TextCrtc: only the cursor's registers can be read, and it blinks as they say", "[text_crtc]") {
  TextCrtc crtc;
  const auto write = [&](int reg, int value) {
    crtc.select(static_cast<std::uint8_t>(reg));
    crtc.write(static_cast<std::uint8_t>(value));
  };
  write(TextCrtc::kCursorHigh, 0xC1);
  CHECK(crtc.read() == 0x01);
  write(TextCrtc::kCursorLow, 0x23);
  CHECK(crtc.read() == 0x23);
  write(TextCrtc::kColumns, 80);
  CHECK(crtc.read() == 0);
  write(31, 5); // (there is none)
  CHECK(crtc.columns() == 80);

  write(TextCrtc::kCursorStart, 0x07);
  write(TextCrtc::kCursorEnd, 8);
  CHECK(crtc.cursor() == 0x123);
  CHECK(crtc.cursor_on_line(7));
  CHECK_FALSE(crtc.cursor_on_line(9));
  write(TextCrtc::kCursorStart, 0x20);
  CHECK(crtc.cursor() == -1);
  write(TextCrtc::kCursorStart, 0x40);
  int lit = 0;
  for (int frame = 0; frame < 32; ++frame) {
    lit += crtc.cursor() >= 0 ? 1 : 0;
    crtc.end_frame();
  }
  CHECK(lit == 16);
}
