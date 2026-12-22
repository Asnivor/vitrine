// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <bit>
#include <compare>
#include <cstdint>

namespace vitrine::devices::x87 {

// 128 bits, unsigned, for significands on their way to being rounded. The same on every compiler.
struct UInt128 {
  std::uint64_t high = 0;
  std::uint64_t low = 0;

  friend constexpr bool operator==(const UInt128&, const UInt128&) = default;
  friend constexpr std::strong_ordering operator<=>(const UInt128&, const UInt128&) = default;

  [[nodiscard]] constexpr bool is_zero() const { return (high | low) == 0; }
  [[nodiscard]] constexpr int leading_zeros() const {
    return high != 0 ? std::countl_zero(high) : 64 + std::countl_zero(low);
  }
};

constexpr UInt128 operator+(UInt128 a, UInt128 b) {
  const std::uint64_t low = a.low + b.low;
  return {a.high + b.high + (low < a.low ? 1U : 0U), low};
}

constexpr UInt128 operator-(UInt128 a, UInt128 b) {
  return {a.high - b.high - (a.low < b.low ? 1U : 0U), a.low - b.low};
}

constexpr UInt128 operator|(UInt128 a, std::uint64_t b) { return {a.high, a.low | b}; }

constexpr UInt128 shift_left(UInt128 a, int count) {
  if (count == 0) {
    return a;
  }
  if (count >= 128) {
    return {};
  }
  if (count >= 64) {
    return {a.low << (count - 64), 0};
  }
  return {(a.high << count) | (a.low >> (64 - count)), a.low << count};
}

constexpr UInt128 shift_right(UInt128 a, int count) {
  if (count == 0) {
    return a;
  }
  if (count >= 128) {
    return {};
  }
  if (count >= 64) {
    return {0, a.high >> (count - 64)};
  }
  return {a.high >> count, (a.low >> count) | (a.high << (64 - count))};
}

// shift_right, with the lowest bit set if any bit fell out.
constexpr UInt128 shift_right_sticky(UInt128 a, int count) {
  const UInt128 result = shift_right(a, count);
  return shift_left(result, count) == a && count < 128 ? result : a.is_zero() ? a : result | 1;
}

constexpr UInt128 multiply_whole(std::uint64_t a, std::uint64_t b) {
  constexpr std::uint64_t kLow = 0xFFFFFFFF;
  const std::uint64_t low = (a & kLow) * (b & kLow);
  const std::uint64_t middle1 = (a >> 32) * (b & kLow);
  const std::uint64_t middle2 = (a & kLow) * (b >> 32);
  const std::uint64_t carry = (low >> 32) + (middle1 & kLow) + (middle2 & kLow);
  return {(a >> 32) * (b >> 32) + (middle1 >> 32) + (middle2 >> 32) + (carry >> 32), (carry << 32) | (low & kLow)};
}

} // namespace vitrine::devices::x87
