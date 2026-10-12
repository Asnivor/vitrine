// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <numeric>

namespace vitrine {

// An exact, always-normalised positive rational, used wherever BizHawk uses a numerator/denominator
// pair, e.g. a core's refresh rate: the CPC's 16'000'000 / (1024 * 312) Hz must not be rounded,
// or A/V dumps and audio rate control drift over a long session.
struct Rational {
  std::uint64_t num = 0;
  std::uint64_t den = 1;

  constexpr Rational() = default;
  constexpr Rational(std::uint64_t n, std::uint64_t d) : num(n), den(d) {
    // A zero denominator is a programming error; collapse to 0/1 rather than divide by zero.
    if (den == 0) {
      num = 0;
      den = 1;
      return;
    }
    const std::uint64_t g = std::gcd(num, den);
    if (g > 1) {
      num /= g;
      den /= g;
    }
  }

  [[nodiscard]] constexpr double to_double() const { return static_cast<double>(num) / static_cast<double>(den); }

  // Floor of (value * this), computed without overflow for value * num < 2^64.
  [[nodiscard]] constexpr std::uint64_t scale_floor(std::uint64_t value) const { return value * num / den; }

  friend constexpr bool operator==(const Rational&, const Rational&) = default;
};

} // namespace vitrine
