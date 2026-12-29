// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>

namespace vitrine::cores {

// A dot of a slow liquid crystal panel, `sixteenths` of the way from one colour to another; it always gets there in the
// end.
[[nodiscard]] inline std::uint32_t slow_dot(std::uint32_t from, std::uint32_t to, int sixteenths) {
  constexpr int kWhole = 16;
  constexpr std::uint32_t kOpaque = 0xFF000000;
  if (from == to) {
    return to;
  }
  std::uint32_t color = kOpaque;
  for (const unsigned shift : {0U, 8U, 16U}) {
    const int before = static_cast<int>(from >> shift & 0xFF);
    const int way = static_cast<int>(to >> shift & 0xFF) - before;
    const int step = way * sixteenths / kWhole;
    color |= static_cast<std::uint32_t>(before + (step != 0 ? step : way)) << shift;
  }
  return color;
}

} // namespace vitrine::cores
