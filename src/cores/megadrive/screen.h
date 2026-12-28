// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>
#include <vector>

namespace vitrine::cores::megadrive {

// Nothing lies over the console's picture.
struct NothingOver {
  std::span<const std::uint16_t> operator()(int /*line*/) const { return {}; }
};
[[nodiscard]] constexpr std::uint32_t colour_of_15_bits(std::uint16_t colour) {
  const auto level = [colour](int first) {
    const std::uint32_t part = colour >> first & 0x1F;
    return part << 3 | part >> 2;
  };
  return 0xFF000000U | level(0) << 16 | level(5) << 8 | level(10);
}

// The picture of a console with the 315-5313, out of the chip's rows into `picture`, with its border or without. Most
// programs keep one width; where a picture has rows of both, all are drawn on 1280 dots.
//
// `line_over(int)` gives a line of a second picture, 320 dots of 15 bits: they show where the console's has its
// backdrop only, and everywhere if bit 15 is set. A line that is empty doesn't show.
template <class Vdp, class Over = NothingOver>
[[nodiscard]] emu::VideoView arrange_picture(const Vdp& vdp, bool pal, bool border, std::vector<std::uint32_t>& picture,
                                             const Over& line_over = {}) {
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
  constexpr bool kOver = !std::is_same_v<Over, NothingOver>;
  // The row's dots lie `per` to `of` on the other picture's, from `first` on.
  [[maybe_unused]] const auto lay_over = [&](std::uint32_t* row, std::size_t y, int width, int first, int per, int of) {
    const int weave = rows.woven ? 2 : 1;
    const int top = border ? static_cast<int>((vdp.picture(false).pixels - rows.pixels) / Vdp::kPitch) : 0;
    const int index = static_cast<int>(y) - top;
    const std::span<const std::uint16_t> over =
        index >= 0 ? line_over(index / weave) : std::span<const std::uint16_t>{};
    const int most = static_cast<int>(over.size());
    for (int x = 0; x < width; ++x) {
      std::uint32_t& dot = row[x];
      const int place = x < first ? most : (x - first) * per / of;
      if (place < most) {
        const std::uint16_t colour = over[static_cast<std::size_t>(place)];
        if ((colour & 0x8000) != 0 || dot >> 24 == Vdp::kBackdropMark) {
          dot = colour_of_15_bits(colour);
        }
      }
      dot |= 0xFF000000U;
    }
  };
  if (wide_ones == height || (wide_ones == 0 && !kOver)) {
    const int width = row_width(wide_ones != 0);
    picture.resize(static_cast<std::size_t>(width) * height);
    for (std::size_t y = 0; y < height; ++y) {
      std::copy_n(rows.pixels + static_cast<std::ptrdiff_t>(y) * Vdp::kPitch + skipped, width,
                  picture.begin() + static_cast<std::ptrdiff_t>(y) * width);
      if constexpr (kOver) {
        lay_over(picture.data() + static_cast<std::ptrdiff_t>(y) * width, y, width, border ? Vdp::kLeftBorder : 0, 1,
                 1);
      }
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
    if constexpr (kOver) {
      // The other picture's first dot comes a little later than that of a row of 256.
      constexpr int kLater = 13;
      const int left = border ? Vdp::kLeftBorder * kFineWidth / width : 0;
      const int span = (wide[y] != 0 ? Vdp::kWideDots : Vdp::kNarrowDots) * kFineWidth / width;
      lay_over(to, y, kFineWidth, left + (wide[y] != 0 ? 0 : kLater * span / kFineWidth), Vdp::kWideDots, span);
    }
  }
  return {picture.data(), kFineWidth, rows.height, kFineWidth, full, lines};
}

} // namespace vitrine::cores::megadrive
