// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// The palette and bitmap layout follow MAME src/mame/micronique/hec2hrp_v.cpp (JJ Stacino,
// BSD-3-Clause; see THIRD-PARTY-NOTICES.md).

#include "cores/hector/video.h"

#include <algorithm>

namespace vitrine::cores::hector {
namespace {

// MAME hec2hrp_v.cpp init_palette: eight full-brightness colours then the same at half brightness.
constexpr std::uint32_t kPens[16] = {0xFF000000, 0xFFFF0000, 0xFF00FF00, 0xFFFFFF00, 0xFF0000FF, 0xFFFF00FF,
                                     0xFF00FFFF, 0xFFFFFFFF, 0xFF000000, 0xFF800000, 0xFF008000, 0xFF808000,
                                     0xFF000080, 0xFF800080, 0xFF008080, 0xFF808080};

} // namespace

Video::Video() : pixels_(static_cast<std::size_t>(kPitch) * kMaxHeight, kPens[0]) {}

void Video::reset_colours() { colours_ = {0, 1, 7, 3}; }

void Video::clear(int width, int height) {
  for (int y = 0; y < height; ++y) {
    std::fill_n(pixels_.data() + static_cast<std::ptrdiff_t>(y) * kPitch, width, kPens[0]);
  }
}

void Video::draw_hr(std::span<const std::uint8_t> vram, int height_lines, int bytes_per_line, int visible_width,
                    int visible_height) {
  const auto width = visible_width + 2 * kBorder;
  const auto height = visible_height + 2 * kBorder;
  clear(width, height);
  if (vram.size() < static_cast<std::size_t>(height_lines) * static_cast<std::size_t>(bytes_per_line)) {
    return;
  }
  for (int y = 0; y < height_lines && y < visible_height; ++y) {
    auto* row = pixels_.data() + static_cast<std::ptrdiff_t>(y + kBorder) * kPitch + kBorder;
    for (int x_byte = 0; x_byte < bytes_per_line; ++x_byte) {
      const std::uint8_t gfx = vram[static_cast<std::size_t>(y * bytes_per_line + x_byte)];
      for (int pixel = 0; pixel < 4; ++pixel) {
        const int x = x_byte * 4 + pixel;
        if (x >= visible_width) {
          break;
        }
        const std::uint8_t pen = static_cast<std::uint8_t>((gfx >> (pixel * 2)) & 3);
        row[x] = kPens[colours_[pen] & 15];
      }
    }
  }
  width_ = width;
  height_ = height;
}

void Video::draw_80c(std::span<const std::uint8_t> vram) {
  constexpr int kWidth = k80Width + 2 * kBorder;
  constexpr int kHeight = k80Height + 2 * kBorder;
  clear(kWidth, kHeight);
  if (vram.size() < static_cast<std::size_t>(k80Height) * 64) {
    width_ = kWidth;
    height_ = kHeight;
    return;
  }
  for (int y = 0; y < k80Height; ++y) {
    auto* row = pixels_.data() + static_cast<std::ptrdiff_t>(y + kBorder) * kPitch + kBorder;
    for (int x_byte = 0; x_byte < 64; ++x_byte) {
      const std::uint8_t gfx = vram[static_cast<std::size_t>(y * 64 + x_byte)];
      for (int bit = 0; bit < 8; ++bit) {
        const int x = x_byte * 8 + bit;
        if (x >= k80Width) {
          break;
        }
        // MAME hector_80c draws BIT(gfx, i) ? 7 : 0: least significant bit leftmost, fixed white/black.
        row[x] = kPens[(gfx & (1 << bit)) != 0 ? 7 : 0];
      }
    }
  }
  width_ = kWidth;
  height_ = kHeight;
}

void Video::render(std::span<const std::uint8_t> low_vram, std::span<const std::uint8_t> high_vram,
                   bool high_resolution, bool mode_80c) {
  if (!high_resolution) {
    draw_hr(low_vram, 78, 32, kLowWidth, kLowHeight);
  } else if (mode_80c) {
    draw_80c(high_vram);
  } else {
    draw_hr(high_vram, 228, 64, kHighWidth, kHighHeight);
  }
}

emu::VideoView Video::view() const { return {pixels_.data(), width_, height_, kPitch, width_, width_ * 3 / 4, 1}; }

} // namespace vitrine::cores::hector
