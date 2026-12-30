// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <compare>
#include <cstdint>

namespace vitrine::devices::mm57109 {

// A decimal number of eighteen digits, for the functions of a calculator chip. It uses whole numbers alone, so that the
// results are the same on every computer.
//
// The value is mantissa * 10^(exponent - 17), and the mantissa has eighteen digits unless the number is zero.
struct Decimal {
  static constexpr int kDigits = 18;

  bool negative = false;
  int exponent = 0;
  std::uint64_t mantissa = 0;

  // value * 10^power
  [[nodiscard]] static Decimal of(std::uint64_t value, int power = 0);

  [[nodiscard]] bool zero() const { return mantissa == 0; }
  [[nodiscard]] Decimal magnitude() const { return {false, exponent, mantissa}; }
  [[nodiscard]] Decimal operator-() const { return {mantissa != 0 && !negative, exponent, mantissa}; }

  // Rounded to `digits` digits, half away from zero.
  [[nodiscard]] Decimal rounded(int digits) const;
  // The whole part, towards zero. Of a number of 10^18 or more, the number itself.
  [[nodiscard]] Decimal whole() const;
  // As a whole number, which has to be below 10^18.
  [[nodiscard]] std::int64_t to_int() const;
};

[[nodiscard]] Decimal operator+(const Decimal& a, const Decimal& b);
[[nodiscard]] Decimal operator-(const Decimal& a, const Decimal& b);
[[nodiscard]] Decimal operator*(const Decimal& a, const Decimal& b);
[[nodiscard]] Decimal operator/(const Decimal& a, const Decimal& b); // b isn't zero
[[nodiscard]] std::strong_ordering operator<=>(const Decimal& a, const Decimal& b);
[[nodiscard]] inline bool operator==(const Decimal& a, const Decimal& b) { return (a <=> b) == 0; }

[[nodiscard]] Decimal square_root(const Decimal& x);     // x >= 0
[[nodiscard]] Decimal natural_log(const Decimal& x);     // x > 0
[[nodiscard]] Decimal power_of_ten(const Decimal& x);    // |x| < 1000
[[nodiscard]] Decimal sine_of_degrees(const Decimal& x); // |x| < 10^6
[[nodiscard]] Decimal cosine_of_degrees(const Decimal& x);
[[nodiscard]] Decimal arctangent_in_degrees(const Decimal& x);

inline constexpr Decimal kPi{false, 0, 314159265358979324};
inline constexpr Decimal kLn10{false, 0, 230258509299404568};

} // namespace vitrine::devices::mm57109
