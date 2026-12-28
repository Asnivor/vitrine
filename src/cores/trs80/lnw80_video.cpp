// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Robbbert
// Derived from: MAME @ db241df3f0
//               src/mame/trs/lnw80.cpp (the character generator's wiring and the graphics RAM's layout)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
// The modes are the LNW80 technical manual's ("Video Modes"), which goes further than MAME: mode 1 shows the text with
// the graphics, mode 2's colours show only where the text screen is lit, and the graphics RAM's last quarter has a set
// of columns 64-79 for each text row.

#include "cores/trs80/lnw80_video.h"

namespace vitrine::cores::trs80 {

namespace {

// The eight colours as the RGB socket has them, three signals each on or off.
constexpr std::array<std::uint32_t, 8> kColours = {
    0xFFFFFFFF, // white
    0xFF00FF00, // green
    0xFFFFFF00, // yellow
    0xFFFF0000, // red
    0xFFFF00FF, // magenta
    0xFF0000FF, // blue
    0xFF00FFFF, // blue-green
    0xFF000000, // black
};
constexpr std::uint32_t kWhite = 0xFFFFFFFF;
constexpr std::uint32_t kBlack = 0xFF000000;
constexpr int kDots = 6;
constexpr int kTextColumns = 64;

} // namespace

void Lnw80Video::text_line(std::span<const std::uint8_t> video_ram, int row, int line, bool wide, Line& dots) const {
  // The character generator's address lines are not wired in order, nor are its data lines (left to right).
  constexpr std::array<std::size_t, 8> kLineOffset = {0, 0x200, 0x100, 0x300, 1, 0x201, 0x101, 0x301};
  constexpr std::array<int, kDots> kDotBit = {2, 1, 6, 7, 5, 3};
  const int step = wide ? 2 : 1;
  dots.fill(false);
  for (int column = 0; column < kTextColumns; column += step) {
    const std::uint8_t code = video_ram[static_cast<std::size_t>(row * kTextColumns + column)];
    std::uint8_t glyph = 0;
    if ((code & 0x80) == 0 && line < 8) {
      glyph = chargen_[(static_cast<std::size_t>(code) << 1) | kLineOffset[static_cast<std::size_t>(line)]];
    }
    const int band = (line & 0x0C) >> 1;  // two blocks across, a band of them every four lines
    for (int dot = 0; dot < kDots; ++dot) {
      const bool lit = (code & 0x80) != 0 ? ((code >> (band + dot / 3)) & 1) != 0
                                          : ((glyph >> kDotBit[static_cast<std::size_t>(dot)]) & 1) != 0;
      for (int copy = 0; copy < step; ++copy) {
        dots[static_cast<std::size_t>(column * kDots + dot * step + copy)] = lit;
      }
    }
  }
}

void Lnw80Video::render(std::span<const std::uint8_t> video_ram, std::span<const std::uint8_t> graphics,
                        std::uint8_t mode, bool wide, std::uint32_t* out) const {
  const bool hires = (mode & kHires) != 0;
  const bool colour = (mode & kColour) != 0;
  const std::uint32_t lit = (mode & kInverse) != 0 ? kBlack : kWhite;
  const std::uint32_t unlit = (mode & kInverse) != 0 ? kWhite : kBlack;
  Line text{};
  for (int row = 0; row < 16; ++row) {
    for (int line = 0; line < 12; ++line) {
      text_line(video_ram, row, line, wide, text);
      for (int column = 0; column < kWidth / kDots; ++column) {
        const std::uint8_t cell = graphics[graphics_address(row, line, column)];
        // In the hi-res colour mode the text RAM holds each cell's two colours. The video address counter has six bits
        // for the column, so the last sixteen columns take theirs from the first.
        const std::uint8_t pair =
            hires ? video_ram[static_cast<std::size_t>(row * kTextColumns + column % kTextColumns)] : cell;
        for (int dot = 0; dot < kDots; ++dot) {
          const bool text_dot = text[static_cast<std::size_t>(column * kDots + dot)];
          const bool graphics_dot = ((cell >> dot) & 1) != 0;
          if (colour) {
            const auto chosen = static_cast<std::size_t>((dot < 3 ? pair >> 3 : pair) & 7);
            *out++ = (hires ? graphics_dot : text_dot) ? kColours[chosen] : kBlack;
          } else {
            *out++ = text_dot || (hires && graphics_dot) ? lit : unlit;
          }
        }
      }
    }
  }
}

} // namespace vitrine::cores::trs80
