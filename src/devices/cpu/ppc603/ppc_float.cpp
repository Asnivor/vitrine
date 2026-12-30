// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/ppc603/ppc_float.h"

#include <array>
#include <cfenv>
#include <cstddef>

namespace vitrine::devices::ppc {

std::uint64_t single_to_register(std::uint32_t single) {
  const std::uint64_t sign = std::uint64_t{single >> 31} << 63;
  const std::uint32_t exponent = (single >> 23) & 0xFF;
  std::uint32_t fraction = single & 0x7FFFFF;
  if (exponent == 0xFF) {
    return sign | kInfinity | std::uint64_t{fraction} << 29;
  }
  if (exponent != 0) {
    return sign | std::uint64_t{exponent + 896} << 52 | std::uint64_t{fraction} << 29;
  }
  if (fraction == 0) {
    return sign;
  }
  const int shift = std::countl_zero(fraction) - 8;
  fraction = (fraction << shift) & 0x7FFFFF;
  return sign | static_cast<std::uint64_t>(897 - shift) << 52 | std::uint64_t{fraction} << 29;
}

std::uint32_t register_to_single(std::uint64_t bits) {
  const std::uint32_t exponent = static_cast<std::uint32_t>(bits >> 52) & 0x7FF;
  if (exponent > 896 || is_zero(bits)) {
    return static_cast<std::uint32_t>(bits >> 32 & 0xC0000000u) | static_cast<std::uint32_t>(bits >> 29 & 0x3FFFFFFFu);
  }
  const auto sign = static_cast<std::uint32_t>(bits >> 32) & 0x80000000u;
  if (exponent < 874) {
    return sign; // the manual leaves it undefined
  }
  const std::uint64_t fraction = (bits & 0x000FFFFFFFFFFFFFull) | 0x0010000000000000ull;
  return sign | static_cast<std::uint32_t>(fraction >> (29 + 897 - exponent));
}

std::uint32_t result_class(std::uint64_t bits, bool single) {
  const bool negative = (bits & kSign) != 0;
  if (is_nan(bits)) {
    return 0x11;
  }
  if (is_infinite(bits)) {
    return negative ? 0x09 : 0x05;
  }
  if (is_zero(bits)) {
    return negative ? 0x12 : 0x02;
  }
  const std::uint64_t exponent = bits >> 52 & 0x7FF;
  if (exponent == 0 || (single && exponent < 897)) {
    return negative ? 0x18 : 0x14;
  }
  return negative ? 0x08 : 0x04;
}

void set_rounding(std::uint32_t mode) {
  static constexpr std::array<int, 4> kModes{FE_TONEAREST, FE_TOWARDZERO, FE_UPWARD, FE_DOWNWARD};
  std::fesetround(kModes[mode & 3]);
}

RoundingScope::RoundingScope(std::uint32_t mode) : before_(std::fegetround()) { set_rounding(mode); }
RoundingScope::~RoundingScope() { std::fesetround(before_); }

} // namespace vitrine::devices::ppc
