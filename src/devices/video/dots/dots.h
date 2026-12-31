// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// A byte of picture memory as its eight dots: a table, for drawing eight at once.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// Eight dots in the eight bytes of a number, the first in the lowest byte. Planes go together with | and a shift.
using Dots = std::uint64_t;

namespace dots_detail {
inline constexpr std::array<Dots, 256> kDots = [] {
  std::array<Dots, 256> table{};
  for (std::size_t byte = 0; byte < table.size(); ++byte) {
    for (int dot = 0; dot < 8; ++dot) {
      table[byte] |= static_cast<Dots>(byte >> (7 - dot) & 1) << (dot * 8);
    }
  }
  return table;
}();
} // namespace dots_detail

// Each dot 0 or 1, the byte's highest bit first.
[[nodiscard]] constexpr Dots dots_of(std::uint8_t byte) { return dots_detail::kDots[byte]; }

// The dot at a place, 0 to 7.
[[nodiscard]] constexpr std::size_t dot_at(Dots dots, int place) {
  return static_cast<std::size_t>(dots >> (place * 8) & 0xFF);
}

} // namespace vitrine::devices
