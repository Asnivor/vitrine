// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/optical/laserdisc/laser_picture.h"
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

inline constexpr int kFineWidth = 1280; // of a picture with both widths of rows

// The picture of a console with the 315-5313, out of the chip's rows into `picture`, with its border or without. Most
// programs keep one width; where a picture has rows of both, all are drawn on 1280 dots.
//
// `line_over(int)` gives a line of a second picture, 320 dots of 15 bits: they show where the console's has its
// backdrop only, and everywhere if bit 15 is set. A line that is empty doesn't show.
template <class Vdp, class Over = NothingOver>
[[nodiscard]] emu::VideoView arrange_picture(const Vdp& vdp, bool pal, bool border, std::vector<std::uint32_t>& picture,
                                             const Over& line_over = {}) {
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

// The same before a LaserDisc's picture, for which 1280 dots and both of its fields are worth it. American rows only.
template <class Vdp>
[[nodiscard]] emu::VideoView arrange_before_laser(const Vdp& vdp, bool border, std::vector<std::uint32_t>& picture,
                                                  const devices::optical::LaserPicture& laser) {
  constexpr int kShown = 585; // as above
  constexpr int kSide = Vdp::kLeftBorder + Vdp::kRightBorder;
  constexpr int kFieldLines = 263;
  // A disc's line of 910 dots against a console's one, whose narrow dots are 5 units and whose wide ones 4: the picture
  // begins 118 dots into it, and 1495 units go on what is left. The first line of the console's picture is its 31st.
  // All by eye, on a console, by ares's authors.
  constexpr int kDiscDots = 910;
  constexpr int kBlankDots = 118;
  constexpr int kUnits = 1495;
  constexpr int kFirstLine = 30;
  constexpr int kNarrowDot = 5, kWideDot = 4;
  constexpr int kNarrowFirst = 8 * kNarrowDot, kWideFirst = 17 * kWideDot; // units before the left border
  const typename Vdp::Rows rows = vdp.picture(border);
  const int weave = rows.woven ? 2 : 1;
  const int lines = rows.height / weave;
  const auto top = static_cast<int>((vdp.picture(false).pixels - rows.pixels) / Vdp::kPitch) / weave;
  const int first_row = static_cast<int>((rows.pixels - vdp.picture(true).pixels) / Vdp::kPitch);
  picture.resize(static_cast<std::size_t>(kFineWidth) * static_cast<std::size_t>(lines) * 2);
  for (int y = 0; y < lines * 2; ++y) {
    const int source = rows.woven ? y : y / 2;
    const bool wide = vdp.wide_rows()[static_cast<std::size_t>(first_row + source)] != 0;
    const std::uint32_t* const from =
        rows.pixels + static_cast<std::ptrdiff_t>(source) * Vdp::kPitch + (border ? 0 : Vdp::kLeftBorder);
    const std::span<std::uint32_t> to =
        std::span(picture).subspan(static_cast<std::size_t>(y) * kFineWidth, kFineWidth);
    const int width = (wide ? Vdp::kWideDots : Vdp::kNarrowDots) + (border ? kSide : 0);
    for (int x = 0; x < kFineWidth; ++x) {
      to[static_cast<std::size_t>(x)] = from[x * width / kFineWidth];
    }
    if (!laser.mixed) {
      for (std::uint32_t& dot : to) {
        dot |= 0xFF000000U;
      }
      continue;
    }
    const int unit = wide ? kWideDot : kNarrowDot;
    const std::int64_t first = (wide ? kWideFirst : kNarrowFirst) + (border ? 0 : Vdp::kLeftBorder * unit);
    const std::int64_t scale = std::int64_t{laser.width} * 0x10000;
    const auto place = [scale](std::int64_t units, std::int64_t of) {
      return static_cast<std::int32_t>(units * (kDiscDots - kBlankDots) * scale /
                                       (std::int64_t{kUnits} * kDiscDots * of));
    };
    const bool second = laser.woven ? (y & 1) != 0 : laser.even;
    devices::optical::LaserRow where;
    where.line = std::clamp(y / 2 - top + kFirstLine, 0, kFieldLines - 2) + (second ? kFieldLines : 0);
    where.first = static_cast<std::int32_t>(std::int64_t{kBlankDots} * scale / kDiscDots) + place(first, 1);
    where.dot = place(std::int64_t{width} * unit, kFineWidth);
    devices::optical::put_laser_behind(laser, where, to);
  }
  const int full = border ? kShown * (Vdp::kWideDots + kSide) / Vdp::kWideDots : kShown;
  return {picture.data(), kFineWidth, lines * 2, kFineWidth, full, lines * 2};
}

} // namespace vitrine::cores::megadrive
