// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Nathan Woods, R. Belmont
// Derived from: MAME src/mame/apple/apple3_m.cpp, apple3_v.cpp and apple3.cpp (BSD-3-Clause)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/apple3/video.h"

#include <algorithm>

namespace vitrine::cores::apple3 {
namespace {

constexpr std::uint32_t kBlackPixel = 0xFF000000u;
constexpr std::uint8_t kBlack = 0;
constexpr std::uint8_t kWhite = 15;
constexpr std::uint8_t kGraphicsColours = 16; // the second half of the palette
constexpr std::uint8_t kNotInverse = 0x80;    // of a character's code
constexpr std::uint8_t kFlashing = 0x80;      // of a row of its dots
constexpr std::uint8_t kGlyphDots = 0x7F;

constexpr std::size_t kTextPage1 = 0x0400;
constexpr std::size_t kTextPage2 = 0x0800;
constexpr std::size_t kGraphicsPage = 0x2000; // in bank 0, whose first byte is at 2000 for the 6502

// The colours as red, green and blue, 0 to 15 each: the text's sixteen, then the graphics'.
constexpr std::array<std::array<std::uint8_t, 3>, 32> kPalette = {{
    {0x0, 0x0, 0x0}, {0x5, 0x0, 0x5}, {0x0, 0x0, 0x9}, {0xD, 0x2, 0xD}, {0x0, 0x7, 0x2}, {0xA, 0xA, 0xA},
    {0x2, 0x2, 0xF}, {0x6, 0xA, 0xF}, {0x8, 0x5, 0x0}, {0xF, 0x6, 0x0}, {0x5, 0x5, 0x5}, {0xF, 0x9, 0xF},
    {0x1, 0xD, 0x0}, {0xE, 0xE, 0x0}, {0x4, 0xE, 0xD}, {0xF, 0xF, 0xF},
    {0x0, 0x0, 0x0}, {0xD, 0x0, 0x3}, {0x0, 0x0, 0x9}, {0xD, 0x2, 0xD}, {0x0, 0x7, 0x2}, {0x5, 0x5, 0x5},
    {0x2, 0x2, 0xF}, {0x6, 0xA, 0xF}, {0x8, 0x5, 0x0}, {0xF, 0x6, 0x0}, {0xA, 0xA, 0xA}, {0xF, 0x9, 0x8},
    {0x1, 0xD, 0x0}, {0xF, 0xF, 0x0}, {0x4, 0xF, 0x9}, {0xF, 0xF, 0xF},
}};

constexpr std::uint32_t pixel(int red, int green, int blue) {
  return kBlackPixel | static_cast<std::uint32_t>(red) << 16 | static_cast<std::uint32_t>(green) << 8 |
         static_cast<std::uint32_t>(blue);
}

// Where a row of text is in its page: the Apple II's order, whose 128 bytes have three rows of 40 and 8 unused.
constexpr std::size_t row_offset(int row) {
  return static_cast<std::size_t>(row % 8) * 0x80 + static_cast<std::size_t>(row / 8) * 0x28;
}
constexpr std::size_t line_offset(int line) {
  return static_cast<std::size_t>(line % 8) * 0x400 + row_offset(line / 8);
}

} // namespace

void Video::power_on() {
  switches_ = 0;
  scroll_ = 0;
  smooth_scroll_ = false;
  font_loading_ = false;
  font_.fill(0);
}

void Video::set_switch(int number, bool on) {
  const auto bit = static_cast<std::uint8_t>(1 << number);
  switches_ = static_cast<std::uint8_t>(on ? switches_ | bit : switches_ & ~bit);
}

void Video::set_scroll_bit(int number, bool on) {
  const auto bit = static_cast<std::uint8_t>(1 << number);
  scroll_ = static_cast<std::uint8_t>(on ? scroll_ | bit : scroll_ & ~bit);
}

// The eight unused bytes at the end of each 128 of the second text page name characters, and those of the first have a
// row of dots for each: the first four a row with an even number, the others the one after it.
void Video::end_blank(std::span<const std::uint8_t> system) {
  if (!font_loading_) {
    return;
  }
  constexpr std::size_t kHoles = 8;
  constexpr std::size_t kFirstHole = 0x78;
  for (std::size_t hole = 0; hole < kHoles; ++hole) {
    const std::size_t offset = hole * 0x80 + kFirstHole;
    for (std::size_t index = 0; index < 8; ++index) {
      const std::size_t code = system[kTextPage2 + offset + index] & 0x7F;
      const std::size_t row = (hole % 4) * 2 + index / 4;
      font_[code * 8 + row] = system[kTextPage1 + offset + index];
    }
  }
}

std::uint8_t Video::glyph(std::uint8_t code, int line, bool flash) const {
  const std::uint8_t dots = font_[static_cast<std::size_t>(code & 0x7F) * 8 + static_cast<std::size_t>(line % 8)];
  const bool inverse = (code & kNotInverse) == 0 && ((dots & kFlashing) == 0 || flash);
  return static_cast<std::uint8_t>((inverse ? ~dots : dots) & kGlyphDots);
}

void Video::text(Dots dots, int line, int column, std::span<const std::uint8_t> system, bool flash) const {
  const std::size_t offset = row_offset(line / 8) + static_cast<std::size_t>(column);
  const std::uint8_t first = system[kTextPage1 + offset];
  const std::uint8_t second = system[kTextPage2 + offset];
  if ((switches_ & kWide) != 0) {
    const int pair = glyph(first, line, flash) | glyph(second, line, flash) << 7;
    for (int dot = 0; dot < kCellDots; ++dot) {
      dots[static_cast<std::size_t>(dot)] = (pair >> dot & 1) != 0 ? kWhite : kBlack;
    }
    return;
  }
  // One page has the characters and the other their colours: the ink in the high half and the paper in the low one.
  const bool page2 = (switches_ & kPage2) != 0;
  const std::uint8_t shape = glyph(page2 ? second : first, line, flash);
  const std::uint8_t colours = page2 ? first : second;
  const bool colour = (switches_ & kColour) != 0;
  const auto ink = colour ? static_cast<std::uint8_t>(colours >> 4) : kWhite;
  const auto paper = colour ? static_cast<std::uint8_t>(colours & 0x0F) : kBlack;
  for (int dot = 0; dot < kCellDots; ++dot) {
    dots[static_cast<std::size_t>(dot)] = (shape >> (dot / 2) & 1) != 0 ? ink : paper;
  }
}

void Video::graphics(Dots dots, int line, int column, std::span<const std::uint8_t> ram) const {
  if (smooth_scroll_) {
    line = line / 8 * 8 + (line + scroll_) % 8;
  }
  const bool wide = (switches_ & kWide) != 0;
  const bool colour = (switches_ & kColour) != 0;
  const bool page2 = (switches_ & kPage2) != 0;
  // The plain mode's pages are 8K; the others' are two of 8K, the second with the colours or the odd columns.
  const std::size_t page = !page2 ? 0 : wide || colour ? 2 * kGraphicsPage : kGraphicsPage;
  const std::size_t offset = page + line_offset(line) + static_cast<std::size_t>(column);
  const std::uint8_t first = ram[offset];
  const std::uint8_t second = ram[offset + kGraphicsPage];

  if (wide && colour) {
    // 140 dots of sixteen colours: every four bits of the 560 a line has.
    const std::size_t even = offset & ~std::size_t{1};
    const std::uint32_t bits =
        (ram[even] & 0x7Fu) | (ram[even + kGraphicsPage] & 0x7Fu) << 7 | (ram[even + 1] & 0x7Fu) << 14 |
        (ram[even + 1 + kGraphicsPage] & 0x7Fu) << 21;
    const int start = (column % 2) * kCellDots;
    for (int dot = 0; dot < kCellDots; ++dot) {
      dots[static_cast<std::size_t>(dot)] = static_cast<std::uint8_t>(bits >> ((start + dot) / 4 * 4) & 0x0F);
    }
    return;
  }
  if (wide) {
    const int pair = (first & 0x7F) | (second & 0x7F) << 7;
    for (int dot = 0; dot < kCellDots; ++dot) {
      dots[static_cast<std::size_t>(dot)] = (pair >> dot & 1) != 0 ? kWhite : kBlack;
    }
    return;
  }
  const auto ink = colour ? static_cast<std::uint8_t>(kGraphicsColours + (second >> 4)) : kWhite;
  const auto paper = colour ? static_cast<std::uint8_t>(kGraphicsColours + (second & 0x0F)) : kBlack;
  for (int dot = 0; dot < kCellDots; ++dot) {
    dots[static_cast<std::size_t>(dot)] = (first >> (dot / 2) & 1) != 0 ? ink : paper;
  }
}

// An Apple II's modes on the same switches. The characters are still those of the character RAM.
void Video::apple2_cell(int line, int column, std::span<const std::uint8_t> ram, bool flash) {
  constexpr int kMixedLine = 160;
  const bool text = (switches_ & kColour) != 0 || ((switches_ & kWide) != 0 && line >= kMixedLine);
  const bool page2 = (switches_ & kPage2) != 0;
  const auto position = static_cast<std::size_t>(column);
  const auto y = static_cast<unsigned>(line);
  const auto x = static_cast<unsigned>(column);
  if (column == 0) {
    apple2_.start_line();
  }
  if (!text && (switches_ & kGraphics) != 0) {
    const std::uint8_t byte = ram[(page2 ? kGraphicsPage : 0) + line_offset(line) + position];
    apple2_.cell(y, x, byte, 0, false, true, false, false, true, flash, {});
    return;
  }
  const auto system = ram.last(0x8000);
  const std::uint8_t byte = system[(page2 ? kTextPage2 : kTextPage1) + row_offset(line / 8) + position];
  // apple2::Video wants a font whose dots are inverted; this one has a single character, drawn already.
  std::array<std::uint8_t, 8> character{};
  character.fill(static_cast<std::uint8_t>(glyph(byte, line, flash) ^ kGlyphDots));
  apple2_.cell(y, x, text ? std::uint8_t{0} : byte, 0, text, false, false, true, true, flash, character);
}

void Video::cell(int line, int column, std::span<const std::uint8_t> ram, bool on, bool emulating, bool flash) {
  emulating_ = emulating;
  if (emulating) {
    apple2_cell(line, column, ram, flash);
    return;
  }
  const Dots dots(dots_.data() + static_cast<std::size_t>(line * kPictureWidth + column * kCellDots), kCellDots);
  if (!on) {
    std::fill(dots.begin(), dots.end(), kBlack);
  } else if ((switches_ & kGraphics) != 0) {
    graphics(dots, line, column, ram);
  } else {
    text(dots, line, column, ram.last(0x8000), flash);
  }
}

// On a monitor without colours, the sixteen are as many shades in the order of their numbers.
void Video::set_monitor(std::string_view name) {
  constexpr int kLevel = 17; // from 0 to 15, to 0 to 255
  const bool colour = name == "colour";
  const std::array<int, 3> phosphor = name == "green"   ? std::array{0x44, 0xFF, 0x60}
                                      : name == "amber" ? std::array{0xFF, 0xB0, 0x44}
                                                        : std::array{0xFF, 0xFF, 0xFF};
  for (std::size_t index = 0; index < colours_.size(); ++index) {
    const auto& rgb = kPalette[index];
    const int shade = static_cast<int>(index % 16);
    colours_[index] = colour ? pixel(rgb[0] * kLevel, rgb[1] * kLevel, rgb[2] * kLevel)
                             : pixel(phosphor[0] * shade / 15, phosphor[1] * shade / 15, phosphor[2] * shade / 15);
  }
  apple2_.settings(colour ? "NTSC" : name == "green" ? "Green" : name == "amber" ? "Amber" : "White");
}

void Video::render() {
  if (emulating_) {
    apple2_.render();
    return;
  }
  image_.fill(kBlackPixel);
  for (int line = 0; line < kLines; ++line) {
    const auto* from = dots_.data() + line * kPictureWidth;
    auto* to = image_.data() + (kTop + line) * kWidth + kLeft;
    for (int dot = 0; dot < kPictureWidth; ++dot) {
      to[dot] = colours_[from[dot]];
    }
  }
}

emu::VideoView Video::view() const {
  if (emulating_) {
    return apple2_.view();
  }
  return {image_.data(), kWidth, kHeight, kWidth, 644, 480};
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("Apple3Video", 1, [&] {
    archive.sync("switches", switches_);
    archive.sync("scroll", scroll_);
    archive.sync("smooth_scroll", smooth_scroll_);
    archive.sync("font_loading", font_loading_);
    archive.sync_array("font", std::span(font_));
    archive.sync("emulating", emulating_);
    if (archive.is_reading()) {
      scroll_ &= 7;
    }
  });
}

} // namespace vitrine::cores::apple3
