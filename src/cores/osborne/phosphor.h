// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>
#include <string_view>

// The colours of the Osbornes' screens: a character is dim or bright.
namespace vitrine::cores::osborne {

inline constexpr std::uint32_t kGreenPhosphor = 0x40FF60;
inline constexpr std::uint32_t kWhitePhosphor = 0xE8F0FF;
inline constexpr std::uint32_t kAmberPhosphor = 0xFFB000;
inline constexpr std::uint32_t kBlack = 0xFF000000;

[[nodiscard]] constexpr std::uint32_t shade(std::uint32_t colour, std::uint32_t percent) {
  std::uint32_t out = kBlack;
  for (int shift = 0; shift < 24; shift += 8) {
    const std::uint32_t part = (colour >> shift) & 0xFF;
    out |= (part * percent / 100) << shift;
  }
  return out;
}

// Black, dim and bright for the "phosphor" setting. `own` is the machine's own tube.
[[nodiscard]] constexpr std::array<std::uint32_t, 3> inks(std::string_view phosphor, std::uint32_t own) {
  std::uint32_t colour = own;
  if (phosphor == "Green") {
    colour = kGreenPhosphor;
  } else if (phosphor == "White") {
    colour = kWhitePhosphor;
  } else if (phosphor == "Amber") {
    colour = kAmberPhosphor;
  }
  return {kBlack, shade(colour, 60), shade(colour, 100)};
}

} // namespace vitrine::cores::osborne
