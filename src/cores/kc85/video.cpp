// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Kevin Thacker, Sandro Ronco
// Derived from: MAME @ db241df3f0 src/mame/ddr/kc_m.cpp (the IRM layouts, palette and video modes)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/kc85/video.h"

#include <algorithm>

namespace vitrine::cores::kc85 {
namespace {

// MAME kc_m.cpp's 24 pens: 16 foreground colours (bit 2 green, bit 1 red, bit 0 blue; the upper
// eight add half of the next component), then 8 darker background colours. rgb_t returns 0x00RRGGBB.
constexpr std::uint32_t kPens[24] = {
    0xFF000000, 0xFF0000FF, 0xFFFF0000, 0xFFFF00FF, 0xFF00FF00, 0xFF00FFFF, 0xFFFFFF00, 0xFFFFFFFF,
    0xFF000000, 0xFFA000FF, 0xFFFFA000, 0xFFFF00A0, 0xFF00FFA0, 0xFF00A0FF, 0xFFA0FF00, 0xFFFFFFFF,
    0xFF000000, 0xFF0000A0, 0xFFA00000, 0xFFA000A0, 0xFF00A000, 0xFF00A0A0, 0xFFA0A000, 0xFFA0A0A0,
};

// The four pens of the high-resolution mode: black, red, cyan, white.
constexpr std::uint32_t kHighPens[4] = {kPens[0], kPens[2], kPens[5], kPens[7]};

} // namespace

Video::Video() { reset(); }

void Video::reset() { pixels_.fill(kPens[0]); }

void Video::render(std::span<const std::uint8_t> irm, bool advanced, bool screen1, bool high_resolution,
                   bool blink_state, bool blink_enable) {
  pixels_.fill(kPens[0]);
  if (irm.size() < 0x4000) {
    return;
  }
  for (int y = 0; y < kActiveHeight; ++y) {
    for (int x = 0; x < (kActiveWidth >> 3); ++x) {
      std::size_t pixel_offset = 0;
      std::size_t colour_offset = 0;
      if (advanced) {
        const std::size_t base = screen1 ? 0x8000 : 0x0000;
        const std::size_t offset = static_cast<std::size_t>(y) | (static_cast<std::size_t>(x) << 8);
        pixel_offset = base + offset;
        colour_offset = base + 0x4000 + offset;
      } else if ((x & 0x20) == 0) {
        // Left 32 columns: the pixel bytes fill 0000-1FFF by a scrambled row order and the colour
        // bytes (shared by each four rows) fill 2800-2FFF.
        pixel_offset = static_cast<std::size_t>((x & 0x1F) | (((y >> 2) & 0x03) << 5) | ((y & 0x03) << 7) |
                                                (((y >> 4) & 0x0F) << 9));
        colour_offset = 0x2800 + static_cast<std::size_t>((x & 0x1F) | (((y >> 2) & 0x3F) << 5));
      } else {
        // Right 8 columns: pixels at 2000-27FF, colour at 3000-31FF.
        pixel_offset =
            0x2000 + static_cast<std::size_t>((x & 0x07) | (((y >> 4) & 0x03) << 3) | (((y >> 2) & 0x03) << 5) |
                                              ((y & 0x03) << 7) | (((y >> 6) & 0x03) << 9));
        colour_offset = 0x3000 + static_cast<std::size_t>((x & 0x07) | (((y >> 4) & 0x03) << 3) |
                                                          (((y >> 2) & 0x03) << 5) | (((y >> 6) & 0x03) << 7));
      }
      if (colour_offset >= irm.size() || pixel_offset >= irm.size()) {
        continue;
      }
      draw_block(x * 8, y, irm[colour_offset], irm[pixel_offset], high_resolution, blink_state, blink_enable);
    }
  }
}

void Video::draw_block(int x, int y, std::uint8_t colour_byte, std::uint8_t gfx_byte, bool high_resolution,
                       bool blink_state, bool blink_enable) {
  std::uint32_t* row = pixels_.data() + static_cast<std::size_t>(y + kBorderY) * kWidth + kBorderX + x;
  if (high_resolution) {
    for (int pixel = 0; pixel < 8; ++pixel) {
      const int pen = ((gfx_byte >> 7) & 0x01) | ((colour_byte >> 6) & 0x02);
      row[pixel] = kHighPens[pen];
      colour_byte = static_cast<std::uint8_t>(colour_byte << 1);
      gfx_byte = static_cast<std::uint8_t>(gfx_byte << 1);
    }
    return;
  }
  const int background_pen = (colour_byte & 0x07) + 16;
  int foreground_pen = (colour_byte >> 3) & 0x0F;
  if ((colour_byte & 0x80) != 0 && blink_state && blink_enable) {
    foreground_pen = background_pen;
  }
  for (int pixel = 0; pixel < 8; ++pixel) {
    row[pixel] = (gfx_byte & 0x80) != 0 ? kPens[foreground_pen] : kPens[background_pen];
    gfx_byte = static_cast<std::uint8_t>(gfx_byte << 1);
  }
}

} // namespace vitrine::cores::kc85
