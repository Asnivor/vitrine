// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <optional>

namespace vitrine::devices {

// The V810's floating point: 32-bit numbers without denormals, infinities or NaNs, rounded to the nearest even. All of
// it in integers, so that every host gives the same bits.
struct V810Float {
  std::uint32_t bits = 0;
  bool inexact = false;
  bool overflow = false;  // the exponent is too low by 192 then, as the chip leaves it
  bool underflow = false; // and the number is zero
};

// Whether the chip refuses the number: a denormal, an infinity or a NaN.
[[nodiscard]] bool v810_reserved(std::uint32_t bits);

[[nodiscard]] V810Float v810_add(std::uint32_t left, std::uint32_t right);
[[nodiscard]] V810Float v810_subtract(std::uint32_t left, std::uint32_t right);
[[nodiscard]] V810Float v810_multiply(std::uint32_t left, std::uint32_t right);
// `divisor` isn't zero.
[[nodiscard]] V810Float v810_divide(std::uint32_t dividend, std::uint32_t divisor);
[[nodiscard]] V810Float v810_from_integer(std::uint32_t value);

struct V810Integer {
  std::uint32_t value = 0;
  bool inexact = false;
};
// To the nearest even, or towards zero with `truncate`; nothing if it doesn't fit.
[[nodiscard]] std::optional<V810Integer> v810_to_integer(std::uint32_t bits, bool truncate);

// Below zero, zero or above it as `left` is less, equal or greater.
[[nodiscard]] int v810_compare(std::uint32_t left, std::uint32_t right);

} // namespace vitrine::devices
