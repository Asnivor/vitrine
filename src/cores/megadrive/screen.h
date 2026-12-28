// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::megadrive {

// The picture of a console with the 315-5313, out of the chip's rows into `picture`, with its border or without. Most
// programs keep one width; where a picture has rows of both, all are drawn on 1280 dots.
template <class Vdp>
[[nodiscard]] emu::VideoView arrange_picture(const Vdp& vdp, bool pal, bool border,
                                             std::vector<std::uint32_t>& picture) {
  constexpr int kFineWidth = 1280;
  constexpr int kSide = Vdp::kLeftBorder + Vdp::kRightBorder;
  const typename Vdp::Rows rows = vdp.picture(border);
  const int lines = rows.woven ? rows.height : rows.height * 2;
  // A dot's shape against a square one at 6.136 MHz and at 7.375 MHz, with the lines doubled
  const int shown = pal ? 710 : 585;
  const int skipped = border ? 0 : Vdp::kLeftBorder;
  const std::size_t height = static_cast<std::size_t>(rows.height);
  const std::span<const std::uint8_t> wide =
      vdp.wide_rows().subspan(static_cast<std::size_t>((rows.pixels - vdp.picture(true).pixels) / Vdp::kPitch), height);
  const auto wide_ones = static_cast<std::size_t>(std::ranges::count(wide, std::uint8_t{1}));
  const auto row_width = [&](bool is_wide) {
    return (is_wide ? Vdp::kWideDots : Vdp::kNarrowDots) + (border ? kSide : 0);
  };
  const int full = border ? shown * row_width(true) / Vdp::kWideDots : shown;
  if (wide_ones == 0 || wide_ones == height) {
    const int width = row_width(wide_ones != 0);
    picture.resize(static_cast<std::size_t>(width) * height);
    for (std::size_t y = 0; y < height; ++y) {
      std::copy_n(rows.pixels + static_cast<std::ptrdiff_t>(y) * Vdp::kPitch + skipped, width,
                  picture.begin() + static_cast<std::ptrdiff_t>(y) * width);
    }
    return {picture.data(), width, rows.height, width, full, lines};
  }
  picture.resize(static_cast<std::size_t>(kFineWidth) * height);
  for (std::size_t y = 0; y < height; ++y) {
    const std::uint32_t* const from = rows.pixels + static_cast<std::ptrdiff_t>(y) * Vdp::kPitch + skipped;
    std::uint32_t* const to = picture.data() + static_cast<std::ptrdiff_t>(y) * kFineWidth;
    const int width = row_width(wide[y] != 0);
    for (int x = 0; x < kFineWidth; ++x) {
      to[x] = from[x * width / kFineWidth];
    }
  }
  return {picture.data(), kFineWidth, rows.height, kFineWidth, full, lines};
}

} // namespace vitrine::cores::megadrive
