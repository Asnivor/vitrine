// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/v810/v810_float.h"

#include <bit>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr std::uint32_t kSign = 0x80000000;
constexpr int kFractionBits = 23;
constexpr std::uint32_t kHidden = 1U << kFractionBits;
constexpr int kBias = 127;
constexpr int kReservedExponent = 0xFF;
constexpr int kCorrection = 192; // what the chip takes off the exponent of a number too large
constexpr int kTop = 63;

[[nodiscard]] constexpr bool negative(std::uint32_t bits) { return (bits & kSign) != 0; }
[[nodiscard]] constexpr bool zero(std::uint32_t bits) { return (bits & ~kSign) == 0; }
[[nodiscard]] constexpr int exponent(std::uint32_t bits) { return static_cast<int>(bits >> kFractionBits & 0xFF); }
// With the bit that isn't written.
[[nodiscard]] constexpr std::uint64_t mantissa(std::uint32_t bits) {
  return zero(bits) ? 0 : (bits & (kHidden - 1)) | kHidden;
}

// mantissa * 2^scale, whose lowest bit stands for all that was lost below it.
V810Float round(bool minus, std::uint64_t mantissa, int scale) {
  const std::uint32_t sign = minus ? kSign : 0;
  if (mantissa == 0) {
    return {.bits = sign};
  }
  const int shift = std::countl_zero(mantissa);
  mantissa <<= shift;
  int power = scale - shift + kTop;

  constexpr int kLost = kTop - kFractionBits;
  constexpr std::uint64_t kHalf = std::uint64_t{1} << (kLost - 1);
  const std::uint64_t rest = mantissa & ((std::uint64_t{1} << kLost) - 1);
  auto kept = static_cast<std::uint32_t>(mantissa >> kLost);
  if (rest > kHalf || (rest == kHalf && (kept & 1) != 0)) {
    ++kept;
  }
  if (kept == kHidden << 1) {
    kept >>= 1;
    ++power;
  }

  V810Float result{.inexact = rest != 0};
  int biased = power + kBias;
  if (biased <= 0) {
    result.bits = sign;
    result.inexact = result.underflow = true;
    return result;
  }
  if (biased >= kReservedExponent) {
    result.overflow = true;
    biased -= kCorrection;
  }
  result.bits = sign | static_cast<std::uint32_t>(biased) << kFractionBits | (kept & (kHidden - 1));
  return result;
}

} // namespace

bool v810_reserved(std::uint32_t bits) {
  return !zero(bits) && (exponent(bits) == 0 || exponent(bits) == kReservedExponent);
}

V810Float v810_add(std::uint32_t left, std::uint32_t right) {
  if (zero(left) && zero(right)) {
    return {.bits = left & right}; // minus zero only from two of them
  }
  if (zero(left) || (!zero(right) && exponent(left) < exponent(right))) {
    std::swap(left, right); // the larger exponent on the left
  }
  constexpr int kGuard = 38; // leaves a bit above for the carry
  const int scale = exponent(left) - kBias - kFractionBits - kGuard;
  const std::uint64_t large = mantissa(left) << kGuard;
  std::uint64_t small = mantissa(right) << kGuard;
  const int distance = zero(right) ? 0 : exponent(left) - exponent(right);
  if (distance > kTop) {
    small = 1;
  } else if (distance > 0) {
    const bool lost = (small & ((std::uint64_t{1} << distance) - 1)) != 0;
    small = small >> distance | (lost ? 1 : 0);
  }
  if (negative(left) == negative(right) || zero(right)) {
    return round(negative(left), large + small, scale);
  }
  if (large == small) {
    return {};
  }
  return large > small ? round(negative(left), large - small, scale) : round(negative(right), small - large, scale);
}

V810Float v810_subtract(std::uint32_t left, std::uint32_t right) { return v810_add(left, right ^ kSign); }

V810Float v810_multiply(std::uint32_t left, std::uint32_t right) {
  return round(negative(left) != negative(right), mantissa(left) * mantissa(right),
               exponent(left) + exponent(right) - 2 * (kBias + kFractionBits));
}

V810Float v810_divide(std::uint32_t dividend, std::uint32_t divisor) {
  constexpr int kGuard = 39;
  const std::uint64_t whole = mantissa(dividend) << kGuard;
  const std::uint64_t part = mantissa(divisor);
  const std::uint64_t quotient = whole / part | (whole % part != 0 ? 1 : 0);
  return round(negative(dividend) != negative(divisor), quotient, exponent(dividend) - exponent(divisor) - kGuard);
}

V810Float v810_from_integer(std::uint32_t value) {
  return round(negative(value), negative(value) ? 0U - value : value, 0);
}

std::optional<V810Integer> v810_to_integer(std::uint32_t bits, bool truncate) {
  constexpr int kLargest = 31; // 2^31 fits only below zero
  if (zero(bits)) {
    return V810Integer{};
  }
  const int power = exponent(bits) - kBias;
  if (power > kLargest) {
    return std::nullopt;
  }
  std::uint64_t whole = 0;
  bool inexact = false;
  if (power >= kFractionBits) {
    whole = mantissa(bits) << (power - kFractionBits);
  } else if (power < -1) {
    inexact = true; // less than a half
  } else {
    const int lost = kFractionBits - power;
    const std::uint64_t half = std::uint64_t{1} << (lost - 1);
    const std::uint64_t rest = mantissa(bits) & ((half << 1) - 1);
    whole = mantissa(bits) >> lost;
    inexact = rest != 0;
    if (!truncate && (rest > half || (rest == half && (whole & 1) != 0))) {
      ++whole;
    }
  }
  const std::uint64_t limit = std::uint64_t{kSign} - (negative(bits) ? 0 : 1);
  if (whole > limit) {
    return std::nullopt;
  }
  const auto value = static_cast<std::uint32_t>(whole);
  return V810Integer{.value = negative(bits) ? 0U - value : value, .inexact = inexact};
}

int v810_compare(std::uint32_t left, std::uint32_t right) {
  const auto place = [](std::uint32_t bits) {
    const auto size = static_cast<std::int64_t>(bits & ~kSign);
    return negative(bits) ? -size : size;
  };
  const std::int64_t difference = place(left) - place(right);
  return difference < 0 ? -1 : (difference > 0 ? 1 : 0);
}

} // namespace vitrine::devices
