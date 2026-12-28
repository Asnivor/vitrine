// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/epoch/scv.cpp (the picture, the colours as measured there),
// copyright-holders Wilbert Pol

#include "cores/scv/picture.h"

#include <algorithm>

namespace vitrine::cores::scv {
namespace {

constexpr std::array<std::uint32_t, 16> kColours = {
    0xFF00009B, 0xFF000000, 0xFF0000FF, 0xFFA100FF, 0xFF00FF00, 0xFFA0FF9D, 0xFF00FFFF, 0xFF00A100,
    0xFFFF0000, 0xFFFFA100, 0xFFFF00FF, 0xFFFFA09F, 0xFFFFFF00, 0xFFA3A000, 0xFFA1A09D, 0xFFFFFFFF};

// The other colour of a sprite in two colours, for the sprites 32 to 47 and 48 to 63 of each 64.
constexpr std::array<std::array<std::uint8_t, 16>, 2> kSecondColours = {
    {{0, 15, 12, 13, 10, 11, 8, 9, 6, 7, 4, 5, 2, 3, 1, 1}, {0, 1, 8, 11, 2, 3, 10, 9, 4, 5, 12, 13, 6, 7, 14, 15}}};

// The first register.
constexpr unsigned kBlocks = 0x01;      // blocks, not nothing
constexpr unsigned kBigBlocks = 0x02;   // of 8 by 8 dots with colours of their own, not of 4 by 4
constexpr unsigned kHalfSprites = 0x04; // 64 of them
constexpr unsigned kSpritesOn = 0x10;
constexpr unsigned kTwoColours = 0x20;
constexpr unsigned kTextRight = 0x40; // characters right of the border column, not left of it
constexpr unsigned kTextBelow = 0x80;

constexpr int kSize = 16; // a pattern's, and a character's height

} // namespace

Picture::Picture() : pixels_(static_cast<std::size_t>(kWidth) * kHeight, kColours[1]) {}

void Picture::begin_line(int line) {
  const int end = kFirstLine + kHeight;
  if (line == kInterruptLine) {
    for (int next = line; next < end; ++next) {
      draw_line(next);
    }
  } else if (line >= kFirstLine && line < kInterruptLine) {
    draw_line(line);
  }
}

void Picture::draw_line(int line) {
  Line dots{};
  draw_background(line, dots);
  if ((memory_[kRegisters] & kSpritesOn) != 0) {
    draw_sprites(line, dots);
  }
  const auto row = static_cast<std::size_t>(line - kFirstLine) * static_cast<std::size_t>(kWidth);
  for (std::size_t dot = 0; dot < static_cast<std::size_t>(kWidth); ++dot) {
    pixels_[row + dot] = kColours[dots[dot + kFirstDot]];
  }
}

void Picture::draw_background(int line, Line& dots) const {
  const unsigned mode = memory_[kRegisters];
  const std::uint8_t block_colours = memory_[kRegisters + 1];
  const std::uint8_t border = memory_[kRegisters + 2]; // where the characters end or begin
  const std::uint8_t text_colours = memory_[kRegisters + 3];
  const auto background = static_cast<std::uint8_t>(block_colours & 0x0F);

  const int row = line / kSize;
  const auto within = static_cast<unsigned>(line % kSize);
  const bool text_row = (row >= border >> 4) == ((mode & kTextBelow) != 0);
  for (std::size_t column = 0; column < 32; ++column) {
    const std::uint8_t value = memory_[kCharacters + static_cast<std::size_t>(row) * 32 + column];
    const bool text = text_row && (column >= 2U * (border & 0x0F)) == ((mode & kTextRight) != 0);
    // Eight dots in two colours, the highest bit first.
    unsigned shape = 0;
    std::uint8_t colour = static_cast<std::uint8_t>(block_colours >> 4);
    std::uint8_t behind = background;
    if (text) {
      shape = within < 8 ? characters_[(value & 0x7FU) * 8 + within] : 0;
      colour = static_cast<std::uint8_t>(text_colours >> 4);
      behind = text_colours & 0x0F;
    } else if ((mode & (kBlocks | kBigBlocks)) == kBlocks) {
      const unsigned pair = value >> (6 - 2 * (within / 4));
      shape = ((pair & 2) != 0 ? 0xF0U : 0U) | ((pair & 1) != 0 ? 0x0FU : 0U);
    } else if ((mode & kBlocks) != 0) {
      colour = static_cast<std::uint8_t>(within < 8 ? value >> 4 : value & 0x0F);
      shape = colour != 0 ? 0xFF : 0;
    }
    for (std::size_t dot = 0; dot < 8; ++dot) {
      dots[column * 8 + dot] = ((shape >> (7 - dot)) & 1) != 0 ? colour : behind;
    }
  }
}

void Picture::draw_shape(int line, const Shape& shape, Line& dots) const {
  constexpr int kDown = 2; // everything is as much lower as its position says
  constexpr std::uint8_t kLeft = 4;
  const int row = static_cast<std::uint8_t>(line - kDown - shape.y);
  if (row < shape.first_row || row >= shape.end_row) {
    return;
  }
  const std::size_t at = shape.pattern * 32U + static_cast<std::size_t>(row / 2) * 4;
  for (std::size_t part = shape.left ? 0 : 2; part < (shape.right ? 4U : 2U); ++part) {
    const auto x = static_cast<std::uint8_t>(shape.x + 4 * part);
    if (x < kLeft) {
      continue;
    }
    const std::uint8_t two_rows = memory_[at + part];
    const unsigned bits = (row & 1) != 0 ? two_rows & 0x0FU : static_cast<unsigned>(two_rows >> 4);
    for (std::size_t dot = 0; dot < 4; ++dot) {
      if (((bits >> (3 - dot)) & 1) != 0) {
        dots[x - kLeft + dot] = shape.colour;
      }
    }
  }
}

void Picture::draw_sprites(int line, Line& dots) const {
  const unsigned mode = memory_[kRegisters];
  const std::size_t count = (mode & kHalfSprites) != 0 ? 64 : 128;
  for (std::size_t index = 0; index < count; ++index) {
    const auto entry = std::span(memory_).subspan(kSprites + index * 4, 4);
    auto y = static_cast<std::uint8_t>(entry[0] & 0xFE);
    auto x = static_cast<std::uint8_t>(entry[2] & 0xFE);
    bool tall = (entry[0] & 1) != 0;
    bool wide = (entry[2] & 1) != 0;
    const auto colour = static_cast<std::uint8_t>(entry[1] & 0x0F);
    int cut = entry[1] >> 4; // pairs of lines missing at its top
    const auto pattern = static_cast<std::uint8_t>(entry[3] & 0x7F);
    if (colour == 0 || y == 0) {
      continue;
    }
    bool left = true;
    bool right = true;
    int first = 0;
    int end = kSize;
    if ((entry[3] & 0x80) != 0) { // a half or a quarter of a pattern
      constexpr std::uint8_t kHalfHeight = 0x40;
      if ((pattern & kHalfHeight) != 0) {
        if (tall) {
          y = static_cast<std::uint8_t>(y - 8);
          first = kSize / 2;
          tall = false;
        } else {
          end = kSize / 2;
        }
      }
      left = !wide;
      right = wide;
      if (wide) {
        x = static_cast<std::uint8_t>(x - 8);
        wide = false;
      }
    }
    const Shape shape{x, y, pattern, colour, std::max(first, 2 * cut), end, left, right};
    draw_shape(line, shape, dots);
    if ((mode & kTwoColours) != 0 && (index & 32) != 0) {
      // Its size's bits say which pattern goes over it in a second colour instead.
      if (wide || tall) {
        Shape second = shape;
        second.colour = kSecondColours[(index >> 4) & 1][colour];
        second.pattern = static_cast<std::uint8_t>(pattern ^ ((wide ? 8 : 0) | (tall ? 1 : 0)));
        draw_shape(line, second, dots);
      }
      continue;
    }
    const auto beside = static_cast<std::uint8_t>(x + kSize);
    const auto below = static_cast<std::uint8_t>(y + kSize);
    if (wide) {
      draw_shape(line, {beside, y, static_cast<std::uint8_t>(pattern | 8), colour, shape.first_row, end, true, true},
                 dots);
    }
    if (tall) {
      cut = (cut & 8) != 0 ? cut & 7 : 0;
      draw_shape(line, {x, below, static_cast<std::uint8_t>(pattern | 1), colour, 2 * cut, kSize, left, right}, dots);
      if (wide) {
        draw_shape(line, {beside, below, static_cast<std::uint8_t>(pattern | 9), colour, 2 * cut, kSize, true, true},
                   dots);
      }
    }
  }
}

void Picture::sync_state(emu::StateArchive& archive) {
  archive.section("scv_picture", 1, [&] { archive.sync_array("memory", std::span(memory_)); });
}

} // namespace vitrine::cores::scv
