// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/cps1/cps1_video.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

using vitrine::devices::Cps1Video;

namespace {

constexpr Cps1Video::Registers kRegisters{
    0x32, 0x0401, {0x00, 0x02}, {0x04, 0x06}, 0x26, {0x28, 0x2A, 0x2C, 0x2E}, 0x30, {0x02, 0x04, 0x08}};
// The first bank for sprites, 80h of the second for scroll 1, the rest for the other two.
constexpr std::array<Cps1Video::Range, 3> kRanges = {{{Cps1Video::kSprites, 0x000, 0x0FF, 0},
                                                      {Cps1Video::kScroll1, 0x100, 0x17F, 1},
                                                      {Cps1Video::kScroll2 | Cps1Video::kScroll3, 0x180, 0x1FF, 1}}};
constexpr Cps1Video::Map kMap{{0x100, 0x100, 0, 0}, kRanges};

constexpr std::uint16_t kAll = 0xFFFF;

struct Bench {
  Bench() : graphics(0x200 * 64, 0xFF) {
    // Every tile is clear but these.
    solid(0x002 * 64, 128, 1); // sprite 1
    solid(0x022 * 64, 128, 2); // sprite 11h, the one below
    solid(0x100 * 64, 64, 3);  // scroll 1's 100h
    solid(0x180 * 64, 128, 4); // scroll 2's C0h
    video.set_board(kRegisters, kMap, graphics);
    video.write_a(0x00, 0x9000);
    video.write_a(0x02, 0x9040);
    video.write_a(0x04, 0x9080);
    video.write_a(0x06, 0x90C0);
    video.write_a(0x0A, 0x9100);
    video.write_b(0x30, 0x3F, kAll);
    for (std::size_t color = 0; color < 0xC00; ++color) {
      memory(0x10000 + color * 2) = static_cast<std::uint16_t>(0xF000 | color);
    }
    // Everything else blank, by tiles that the map doesn't know.
    for (std::size_t at = 0x4000; at < 0x10000; at += 4) {
      memory(at) = 0x3FFF;
    }
    memory(6) = 0xFF00;
    video.write_a(0x22, 0x0E);
    video.write_b(0x26, 0x06CE, kAll); // sprites, scroll 1, 2 and 3 from the top
  }

  void solid(std::size_t at, std::size_t size, unsigned pen) {
    for (std::size_t byte = 0; byte < size; ++byte) {
      graphics[at + byte] = (pen >> (byte & 3) & 1) != 0 ? 0xFF : 0x00;
    }
  }
  std::uint16_t& memory(std::size_t address) { return video.memory()[address / 2]; }
  void sprite(std::size_t number, int x, int y, std::uint16_t code, std::uint16_t attributes) {
    memory(number * 8) = static_cast<std::uint16_t>(x + 64);
    memory(number * 8 + 2) = static_cast<std::uint16_t>(y + 16);
    memory(number * 8 + 4) = code;
    memory(number * 8 + 6) = attributes;
    memory(number * 8 + 14) = 0xFF00;
  }
  void frame() {
    for (int line = 0; line < Cps1Video::kLines; ++line) {
      video.begin_line(line);
    }
  }
  // The number of the colour at a dot: the bench's palette has it in the lowest twelve bits.
  unsigned at(int x, int y) {
    const std::uint32_t pixel = video.pixels()[static_cast<std::size_t>(y * Cps1Video::kWidth + x)];
    const auto part = [&](int shift) {
      constexpr std::array<std::uint32_t, 16> kLevels = {0x00, 0x0F, 0x21, 0x30, 0x44, 0x54, 0x66, 0x75,
                                                         0x89, 0x98, 0xAA, 0xBA, 0xCE, 0xDD, 0xEF, 0xFF};
      return static_cast<unsigned>(std::ranges::find(kLevels, pixel >> shift & 0xFF) - kLevels.begin());
    };
    return part(16) << 8 | part(8) << 4 | part(0);
  }

  std::vector<std::uint8_t> graphics;
  Cps1Video video;
};

} // namespace

TEST_CASE("CPS-1 video: each layer has its tiles, its size and its colours", "[cps1_video]") {
  Bench bench;
  // Columns 9 and 10, row 3 of scroll 1
  const std::size_t odd = 0x4000 + (3 + 9 * 32) * 4;
  const std::size_t even = 0x4000 + (3 + 10 * 32) * 4;
  bench.memory(odd) = bench.memory(even) = 0x100;
  bench.memory(odd + 2) = bench.memory(even + 2) = 5;
  // Column 8, row 5 of scroll 2, and it also is in the second block of rows
  const std::size_t second = 0x8000 + (5 + 8 * 16) * 4;
  bench.memory(second) = 0xC0;
  bench.memory(second + 2) = 6;
  bench.memory(0x8000 + 0x1000 + (1 + 8 * 16) * 4) = 0xC0;
  bench.frame();
  bench.frame();
  CHECK(bench.at(0, 0) != 0);
  CHECK(bench.at(8, 8) == 0x200 + 5 * 16 + 3);
  CHECK(bench.at(16, 8) == 0x200 + 5 * 16 + 3);
  CHECK(bench.at(24, 8) == 0xBFF);
  CHECK(bench.at(64, 64) == 0x400 + 6 * 16 + 4);
  CHECK(bench.at(79, 79) == 0x400 + 6 * 16 + 4);
  CHECK(bench.at(80, 64) == 0xBFF);
  bench.video.write_a(0x12, 192); // row 17 where row 5 was
  bench.frame();
  CHECK(bench.at(64, 64) == 0x400 + 4);
  bench.video.write_b(0x26, 0x06CA, kAll); // scroll 2 off
  bench.frame();
  CHECK(bench.at(64, 64) == 0xBFF);
}

TEST_CASE("CPS-1 video: sprites come a picture later, in blocks, the first on top", "[cps1_video]") {
  Bench bench;
  bench.sprite(0, 100, 50, 0x01, 0x1000 | 7); // one wide, two high
  bench.sprite(1, 104, 50, 0x01, 8);
  bench.frame();
  CHECK(bench.at(100, 50) == 0xBFF);
  bench.frame();
  CHECK(bench.at(100, 50) == 7 * 16 + 1);
  CHECK(bench.at(115, 65) == 7 * 16 + 1);
  CHECK(bench.at(116, 65) == 8 * 16 + 1);
  CHECK(bench.at(100, 66) == 7 * 16 + 2);
  CHECK(bench.at(116, 66) == 0xBFF);
  bench.memory(6) |= 0x40; // upside down
  bench.frame();
  bench.frame();
  CHECK(bench.at(100, 50) == 7 * 16 + 2);
  bench.video.write_a(0x22, 0x800E); // and the whole picture
  bench.frame();
  CHECK(bench.at(383 - 100, 223 - 50) == 7 * 16 + 2);
}

TEST_CASE("CPS-1 video: a scroll hides the sprites over it by pens and groups", "[cps1_video]") {
  Bench bench;
  const std::size_t tile = 0x4000 + (2 + 8 * 32) * 4; // the first shown
  bench.memory(tile) = 0x100;
  bench.memory(tile + 2) = 2 << 7; // group 2
  bench.sprite(0, 0, 0, 0x01, 7);
  bench.frame();
  bench.frame();
  CHECK(bench.at(0, 0) == 7 * 16 + 1);
  bench.video.write_b(0x2C, 1 << 3, kAll);
  bench.frame();
  CHECK(bench.at(0, 0) == 0x203);
  CHECK(bench.at(8, 0) == 7 * 16 + 1);
  bench.video.write_b(0x26, 0x09CE, kAll); // scroll 2 is under them now
  bench.frame();
  CHECK(bench.at(0, 0) == 7 * 16 + 1);
}

TEST_CASE("CPS-1 video: the CPS-B multiplies and says who it is", "[cps1_video]") {
  Bench bench;
  CHECK(bench.video.read_b(0x32) == 0x0401);
  bench.video.write_b(0x00, 0x1234, 0xFF00);
  bench.video.write_b(0x00, 0x1234, 0x00FF);
  bench.video.write_b(0x02, 0x5678, kAll);
  CHECK(bench.video.read_b(0x04) == (0x1234 * 0x5678 & 0xFFFF));
  CHECK(bench.video.read_b(0x06) == 0x1234 * 0x5678 >> 16);
  CHECK(bench.video.read_b(0x10) == 0xFFFF);
}

TEST_CASE("CPS-1 video: pages of the palette, and the time that it takes", "[cps1_video]") {
  Bench bench;
  CHECK(bench.video.begin_line(0) > 90000); // the palette's 768 us
  CHECK(bench.video.begin_line(1) == 72 + 125);
  CHECK(bench.video.begin_line(15) == 72 + 125 + (100 + 98 + 30) * 30);
  CHECK(bench.video.begin_line(16) == 72 + 125);
  CHECK(bench.video.begin_line(23) == 72 + 125 + 100 * 30);
  // The first page that is let through comes first in the RAM
  bench.video.write_b(0x30, 0x24, kAll);
  bench.video.write_a(0x0A, 0x9100);
  bench.frame();
  CHECK(bench.at(383, 223) == 0x7FF); // page 5 is three after page 2
}
