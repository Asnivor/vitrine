// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atari2600/palettes.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace vitrine::cores::atari2600 {

Palette trimmed(const Palette& palette, double degrees) {
  constexpr std::size_t kBrightnesses = 8;
  Palette result = palette;
  if (degrees == 0.0) {
    return result;
  }
  for (std::size_t i = 2 * kBrightnesses; i < palette.size(); ++i) {
    const double turn = static_cast<double>(i / kBrightnesses - 1) * degrees * std::numbers::pi / 180.0;
    const double red = (palette[i] >> 16) & 0xFF;
    const double green = (palette[i] >> 8) & 0xFF;
    const double blue = palette[i] & 0xFF;
    const double y = 0.299 * red + 0.587 * green + 0.114 * blue;
    const double u = (blue - y) * 0.493;
    const double v = (red - y) * 0.877;
    const double turned_u = u * std::cos(turn) - v * std::sin(turn);
    const double turned_v = u * std::sin(turn) + v * std::cos(turn);
    const double new_red = y + turned_v / 0.877;
    const double new_blue = y + turned_u / 0.493;
    const double new_green = (y - 0.299 * new_red - 0.114 * new_blue) / 0.587;
    const auto level = [](double value) {
      return static_cast<std::uint32_t>(std::clamp(std::lround(value), 0L, 255L));
    };
    result[i] = 0xFF000000u | level(new_red) << 16 | level(new_green) << 8 | level(new_blue);
  }
  return result;
}

} // namespace vitrine::cores::atari2600
