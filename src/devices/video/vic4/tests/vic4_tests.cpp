// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/vic4/vic4.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

using namespace vitrine;

// The chip with memory of its own to fetch from.
struct Bench {
  std::vector<std::uint8_t> chip = std::vector<std::uint8_t>(0x80000);
  std::vector<std::uint8_t> colour = std::vector<std::uint8_t>(0x8000);
  std::vector<std::uint8_t> characters = std::vector<std::uint8_t>(0x1000);
  devices::Vic4 vic;

  explicit Bench(bool pal = true) : vic(pal) { vic.set_memory({chip.data(), colour.data(), characters.data()}); }
  void frame() {
    while (!vic.end_raster()) {
    }
  }
  void key(std::uint8_t first, std::uint8_t second) {
    vic.write(0x2F, first);
    vic.write(0x2F, second);
  }
};

constexpr int kTextRowPal = 104 - 16;  // the text's first raster, in the picture's rows
constexpr int kTextLeft = 80;          // where the text begins: the side border's width

} // namespace

TEST_CASE("VIC-IV: a reset leaves BASIC's 80 columns at $0800", "[mega65][vic4]") {
  Bench bench;
  CHECK(bench.vic.personality() == devices::Vic4::Personality::Mega65);
  CHECK(bench.vic.columns() == 80);
  CHECK(bench.vic.text_rows() == 25);
  CHECK(bench.vic.screen_address() == 0x0800);
  CHECK(bench.vic.fast());
  CHECK(bench.vic.very_fast());
  CHECK(bench.vic.rasters() == 624);
  CHECK(Bench(false).vic.rasters() == 526);
}

TEST_CASE("VIC-IV: the hot registers follow $D018, $D031 and the video bank", "[mega65][vic4]") {
  Bench bench;
  bench.vic.write(0x31, 0x00);  // 40 columns
  CHECK(bench.vic.columns() == 40);
  bench.vic.write(0x18, 0x14);  // the C64's screen at $0400
  CHECK(bench.vic.screen_address() == 0x0400);
  CHECK(bench.vic.peek(0x18) == 0x14);
  bench.vic.set_bank(1);
  CHECK(bench.vic.screen_address() == 0x4400);
  bench.vic.write(0x5D, 0x00);  // HOTREG off: the VIC-IV's own registers stay
  bench.vic.write(0x18, 0x24);
  CHECK(bench.vic.screen_address() == 0x4400);
}

TEST_CASE("VIC-IV: $D07B is the last row of text, of any number", "[mega65][vic4]") {
  Bench bench;
  CHECK(bench.vic.peek(0x7B) == 24);
  bench.vic.write(0x7B, 59);
  CHECK(bench.vic.text_rows() == 60);
  bench.vic.write(0x31, 0xE8); // V400, by the hot registers
  CHECK(bench.vic.peek(0x7B) == 49);
}

TEST_CASE("VIC-IV: the key at $D02F chooses the registers that show", "[mega65][vic4]") {
  Bench bench;
  bench.key(0x00, 0x00);
  CHECK(bench.vic.personality() == devices::Vic4::Personality::C64);
  CHECK(bench.vic.peek(0x31) == 0xFF);
  bench.vic.write(0x30, 0x01);  // the C128's 2 MHz bit
  CHECK(bench.vic.c128_fast());
  CHECK(bench.vic.peek(0x30) == 0xFF);
  bench.key(0xA5, 0x96);
  CHECK(bench.vic.personality() == devices::Vic4::Personality::C65);
  CHECK(bench.vic.peek(0x31) == 0xE0);
  CHECK(bench.vic.peek(0x54) == 0xFF);
  bench.key(0x47, 0x53);
  CHECK(bench.vic.personality() == devices::Vic4::Personality::Mega65);
  CHECK(bench.vic.peek(0x54) == 0x40);
}

TEST_CASE("VIC-IV: a character's dots, in its colour on the background", "[mega65][vic4]") {
  Bench bench;
  bench.vic.write(0x30, 0x00);  // the characters from the chip's own 4K
  bench.vic.write(0x20, 0x00);  // black border
  bench.vic.write(0x21, 0x06);  // blue background
  for (int row = 0; row < 8; ++row) {
    bench.characters[8 + static_cast<std::size_t>(row)] = 0xF0;  // character 1: its left half
  }
  bench.chip[0x0800] = 1;
  bench.colour[0] = 1;  // white
  bench.frame();
  const auto line = bench.vic.row(kTextRowPal);
  const std::uint32_t black = line[0], white = line[kTextLeft], blue = line[kTextLeft + 4];
  CHECK(white != black);
  CHECK(white != blue);
  CHECK(blue != black);
  CHECK(line[kTextLeft + 3] == white);
  CHECK(line[kTextLeft + 8] == blue);  // the next character is empty
  CHECK(bench.vic.row(kTextRowPal + 1)[kTextLeft] == white);  // each line of the 200 is two rasters
  CHECK(bench.vic.row(kTextRowPal + 16)[kTextLeft] == blue);  // the second row of text
  CHECK(bench.vic.row(kTextRowPal - 2)[kTextLeft] == black);  // the border above

  bench.vic.write(0x31, 0x60);  // 40 columns: a dot is twice as wide
  bench.vic.write(0x16, 0xC8);
  bench.vic.write(0x18, 0x24);
  bench.chip[0x0800] = 1;
  bench.frame();
  const auto wide = bench.vic.row(kTextRowPal);
  CHECK(wide[kTextLeft] == white);
  CHECK(wide[kTextLeft + 7] == white);
  CHECK(wide[kTextLeft + 8] == blue);
}

TEST_CASE("VIC-IV: the raster interrupt, in the VIC-II's lines and in physical ones", "[mega65][vic4]") {
  Bench bench;
  bench.vic.write(0x19, 0xFF);
  bench.vic.write(0x1A, 0x01);
  bench.vic.write(0x11, 0x1B);
  bench.vic.write(0x12, 100);
  bench.frame();
  bench.vic.write(0x19, 0x01);
  while (bench.vic.raster() < 199) {
    static_cast<void>(bench.vic.end_raster());
  }
  CHECK_FALSE(bench.vic.irq());
  static_cast<void>(bench.vic.end_raster());  // raster 200 is the VIC-II's line 100
  CHECK(bench.vic.irq());
  CHECK((bench.vic.peek(0x19) & 0x81) == 0x81);
  CHECK(bench.vic.peek(0x12) == 100);
  bench.vic.write(0x19, 0x01);
  CHECK_FALSE(bench.vic.irq());

  bench.vic.write(0x79, 0x2C);  // physical raster 300
  bench.vic.write(0x7A, 0x01);
  while (bench.vic.raster() < 299) {
    static_cast<void>(bench.vic.end_raster());
  }
  CHECK_FALSE(bench.vic.irq());
  static_cast<void>(bench.vic.end_raster());
  CHECK(bench.vic.irq());
}

TEST_CASE("VIC-IV: a palette entry, its halves the other way round", "[mega65][vic4]") {
  Bench bench;
  bench.vic.write(0x30, 0x04);  // PAL: colours 0 to 15 from the palette's RAM
  bench.vic.write(0x20, 0x05);
  bench.vic.write_palette(0, 5, 0x21);  // red $12
  bench.vic.write_palette(1, 5, 0x43);  // green $34
  bench.vic.write_palette(2, 5, 0x65);  // blue $56
  CHECK(bench.vic.read_palette(1, 5) == 0x43);
  bench.frame();
  CHECK(bench.vic.row(0)[0] == 0xFF123456u);
}

TEST_CASE("VIC-IV: a sprite's place and size, and what it hits", "[mega65][vic4]") {
  constexpr std::uint32_t kRed = 0xFFFE0000u;
  constexpr int kSpriteLeft = 2 * 100 + 31;
  Bench bench;
  bench.vic.write(0x30, 0x00);
  for (std::size_t i = 0; i < 64; ++i) {
    bench.chip[0x0E00 + i] = 0xFF;
  }
  bench.chip[0x0FF8] = 0x38;  // the pointer, at the end of the screen's 2K
  bench.vic.write(0x00, 100);
  bench.vic.write(0x01, 50);  // the text's first line
  bench.vic.write(0x27, 2);
  bench.vic.write(0x15, 0x01);
  bench.frame();
  const auto line = bench.vic.row(kTextRowPal);
  CHECK(line[kSpriteLeft - 1] != kRed);
  CHECK(line[kSpriteLeft] == kRed);
  CHECK(line[kSpriteLeft + 47] == kRed);  // 24 dots, two of the 800 each
  CHECK(line[kSpriteLeft + 48] != kRed);
  CHECK(bench.vic.row(kTextRowPal + 41)[kSpriteLeft] == kRed);  // 21 lines of two rasters
  CHECK(bench.vic.row(kTextRowPal + 42)[kSpriteLeft] != kRed);
  CHECK(bench.vic.read(0x1F) == 0);

  for (std::size_t row = 0; row < 8; ++row) {
    bench.characters[8 + row] = 0xFF;
  }
  bench.chip[0x0800 + 20] = 1;  // a character under the sprite
  bench.colour[20] = 1;
  bench.vic.write(0x1A, 0x02);
  bench.frame();
  CHECK(bench.vic.irq());
  CHECK(bench.vic.read(0x1F) == 0x01);
  CHECK(bench.vic.read(0x1F) == 0x00);
  bench.vic.write(0x1B, 0x01);  // behind the text's dots
  bench.frame();
  CHECK(bench.vic.row(kTextRowPal)[kTextLeft + 20 * 8] != kRed);
  CHECK(bench.vic.row(kTextRowPal)[kSpriteLeft] == kRed);
}

TEST_CASE("VIC-IV: a bitplane's dots choose the colour", "[mega65][vic4]") {
  Bench bench;
  bench.vic.write(0x30, 0x00);
  bench.vic.write(0x7C, 0xD0);  // the planes in the first 128K
  bench.vic.write(0x33, 0x04);  // plane 0 at $4000
  bench.vic.write(0x32, 0x01);
  bench.vic.write(0x31, 0xF0);
  bench.chip[0x4000] = 0x80;
  bench.frame();
  const auto line = bench.vic.row(kTextRowPal);
  CHECK(line[kTextLeft] == 0xFFFEFFFFu);      // colour 1
  CHECK(line[kTextLeft + 1] == 0xFF000000u);  // colour 0
}

TEST_CASE("VIC-IV: PAL and NTSC both wrap rasters after their frame", "[mega65][vic4]") {
  Bench pal(true);
  int pal_calls = 0;
  while (!pal.vic.end_raster()) {
    ++pal_calls;
  }
  // The PAL frame has 624 physical rasters, numbered 0 through 623.
  CHECK(pal_calls == 623);
  CHECK(pal.vic.raster() == 0);

  Bench ntsc(false);
  int ntsc_calls = 0;
  while (!ntsc.vic.end_raster()) {
    ++ntsc_calls;
  }
  // The NTSC frame has 526 physical rasters, numbered 0 through 525.
  CHECK(ntsc_calls == 525);
  CHECK(ntsc.vic.raster() == 0);
}

TEST_CASE("VIC-IV: sprite and data collision flags clear as registers are read", "[mega65][vic4]") {
  Bench bench;
  bench.vic.write(0x30, 0x00);
  bench.chip[0x0E00] = 0xFF;
  bench.chip[0x0FF8] = 0x38;
  bench.vic.write(0x00, 100);
  bench.vic.write(0x01, 50);
  bench.vic.write(0x27, 2);
  bench.vic.write(0x15, 0x01);
  for (std::size_t row = 0; row < 8; ++row) {
    bench.characters[8 + row] = 0xFF;
  }
  bench.chip[0x0800 + 20] = 1;
  bench.colour[20] = 1;
  bench.vic.write(0x1A, 0x02);
  bench.frame();

  // A sprite dot and a foreground text dot set the data-collision latch.
  CHECK(bench.vic.read(0x1F) == 0x01);
  CHECK(bench.vic.read(0x1F) == 0x00);
  CHECK(bench.vic.read(0x1E) == 0x00);
}

TEST_CASE("VIC-IV: a physical raster compare reaches 623 and is acknowledged", "[mega65][vic4]") {
  Bench bench;
  bench.vic.write(0x19, 0xFF);
  bench.vic.write(0x1A, 0x01);
  bench.vic.write(0x79, 0x6F); // 623 = $26F; $79 holds the low eight bits.
  bench.vic.write(0x7A, 0x02); // $7A bit 7 is clear, so the compare uses physical rasters.
  while (bench.vic.raster() < 622) {
    static_cast<void>(bench.vic.end_raster());
  }
  CHECK_FALSE(bench.vic.irq());
  static_cast<void>(bench.vic.end_raster());
  CHECK(bench.vic.raster() == 623);
  CHECK(bench.vic.irq());
  CHECK((bench.vic.peek(0x19) & 0x81) == 0x81);
  bench.vic.write(0x19, 0x01);
  CHECK_FALSE(bench.vic.irq());
}
