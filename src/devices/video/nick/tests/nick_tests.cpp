// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/nick/nick.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

using vitrine::devices::Nick;

namespace {

// One 16-byte line parameter entry.
void entry(std::vector<std::uint8_t>& ram, int at, int lines, std::uint8_t mb, std::uint8_t lm, std::uint8_t rm,
           std::uint16_t ld1, std::uint16_t ld2, std::initializer_list<std::uint8_t> col) {
  ram[at] = static_cast<std::uint8_t>(256 - lines);
  ram[at + 1] = mb;
  ram[at + 2] = lm;
  ram[at + 3] = rm;
  ram[at + 4] = ld1 & 0xFF;
  ram[at + 5] = ld1 >> 8;
  ram[at + 6] = ld2 & 0xFF;
  ram[at + 7] = ld2 >> 8;
  int i = 8;
  for (const auto c : col) {
    ram[at + i++] = c;
  }
}

// Points Nick at the list at `addr` and starts its clock (RELOAD low then high, as EXOS does).
void start(Nick& nick, std::uint16_t addr) {
  nick.write_port(0x82, static_cast<std::uint8_t>(addr >> 4));
  nick.write_port(0x83, static_cast<std::uint8_t>(0x40 | (addr >> 12)));  // clock on, reload (active low)
  nick.write_port(0x83, static_cast<std::uint8_t>(0xC0 | (addr >> 12)));
}

} // namespace

TEST_CASE("Nick: the colour byte through the board's resistors", "[nick]") {
  Nick nick;
  CHECK(nick.colour(0x49) == 0xFFFF0000u);  // red: bits 0, 3, 6
  CHECK(nick.colour(0x92) == 0xFF00FF00u);  // green: bits 1, 4, 7
  CHECK(nick.colour(0x24) == 0xFF0000FFu);  // blue: bits 2, 5
  CHECK(nick.colour(0xFF) == 0xFFFFFFFFu);
  CHECK(nick.colour(0x01) == 0xFF990000u);  // red's 100R alone: 60% of full scale
}

TEST_CASE("Nick: the display list's vertical sync makes the frame and VINT follows the mode byte", "[nick]") {
  std::vector<std::uint8_t> ram(65536, 0);
  // 4 lines of vertical sync with VINT, then 300 lines of 2-colour pixels, then back to the start
  entry(ram, 0x0000, 4, 0x80, 0, 0, 0, 0, {});
  entry(ram, 0x0010, 250, 0x12, 10, 50, 0x1000, 0, {0x00, 0xFF});
  entry(ram, 0x0020, 50, 0x13, 10, 50, 0x1000, 0, {0x00, 0xFF});  // its reload bit restarts the list
  Nick nick;
  start(nick, 0x0000);
  int frames = 0, vint_lines = 0, since = 0;
  std::vector<int> lengths;
  for (int line = 0; line < 304 * 4; ++line) {
    vint_lines += nick.line(ram.data()) ? 1 : 0;
    ++since;
    if (nick.new_frame()) {
      ++frames;
      lengths.push_back(since);
      since = 0;
    }
  }
  CHECK(frames == 4);
  CHECK(lengths.back() == 304);  // a frame is the list's length
  CHECK(vint_lines == 4 * 4);    // VINT only on the sync entry's lines
}

TEST_CASE("Nick: pixel and character modes draw from the video RAM inside the margins", "[nick]") {
  std::vector<std::uint8_t> ram(65536, 0);
  entry(ram, 0x0000, 2, 0x00, 0, 0, 0, 0, {});                               // vertical sync
  entry(ram, 0x0010, 8, 0x12, 10, 12, 0x1000, 0, {0x00, 0x49});              // pixels, 2 colours, VRES
  entry(ram, 0x0020, 8, 0x08 | 0x10 | 0x01, 20, 21, 0x2000, 0x0300, {0x00, 0x92});  // 128 characters
  ram[0x1000] = 0xF0;          // the pixel line: four set, four clear
  ram[0x2000] = 0x41;          // a character code
  ram[((0x0300 & 0x1FF) << 7) | 0x41] = 0x80;  // its first row (LD2 above the code): the leftmost pixel only
  Nick nick;
  nick.write_port(0x81, 0x24);  // a blue border
  start(nick, 0x0000);
  for (int i = 0; i < 2 + 8 + 8 + 2; ++i) {
    nick.line(ram.data());
  }
  // the first picture is complete once the list comes round to its sync again
  const auto* f = nick.frame();
  const auto px = [&](int x, int y) { return f[y * Nick::kLineWidth + x]; };
  const auto red = nick.colour(0x49), green = nick.colour(0x92), blue = nick.colour(0x24), black = nick.colour(0);
  // the pixel entry's first line (raster line 2): border to slot 10, then the byte's bits a pixel each
  CHECK(px(10 * 16 - 1, 2) == blue);
  CHECK(px(10 * 16, 2) == red);
  CHECK(px(10 * 16 + 3, 2) == red);
  CHECK(px(10 * 16 + 4, 2) == black);
  CHECK(px(12 * 16, 2) == blue);  // the right margin
  // the character entry's first line (raster line 10): the glyph row's top bit, two pixels wide
  CHECK(px(20 * 16, 10) == green);
  CHECK(px(20 * 16 + 1, 10) == green);
  CHECK(px(20 * 16 + 2, 10) == black);
}
