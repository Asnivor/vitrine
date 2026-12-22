// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>

namespace vitrine::devices::x87 {

// The coprocessor's 80-bit number: a 64-bit significand with its leading 1 written out, 15 bits of exponent and the
// sign. A plain value; the arithmetic below is done with integers, so that it is the same on every platform.
struct Float80 {
  std::uint64_t significand = 0;
  std::uint16_t sign_exponent = 0;

  friend constexpr bool operator==(const Float80&, const Float80&) = default;

  static constexpr std::uint64_t kIntegerBit = 0x8000000000000000;
  static constexpr std::uint64_t kQuietBit = 0x4000000000000000;
  static constexpr int kBias = 0x3FFF;

  static constexpr Float80 zero(bool negative = false) { return {0, sign_bit(negative)}; }
  static constexpr Float80 one() { return {kIntegerBit, kBias}; }
  static constexpr Float80 infinity(bool negative = false) {
    return {kIntegerBit, static_cast<std::uint16_t>(sign_bit(negative) | 0x7FFF)};
  }
  // The "real indefinite" that a masked invalid operation gives.
  static constexpr Float80 indefinite() { return {0xC000000000000000, 0xFFFF}; }

  [[nodiscard]] constexpr bool negative() const { return (sign_exponent & 0x8000) != 0; }
  [[nodiscard]] constexpr int exponent() const { return sign_exponent & 0x7FFF; } // biased
  [[nodiscard]] constexpr bool is_zero() const { return exponent() == 0 && significand == 0; }
  [[nodiscard]] constexpr bool is_infinity() const { return exponent() == 0x7FFF && significand == kIntegerBit; }
  [[nodiscard]] constexpr bool is_nan() const {
    return exponent() == 0x7FFF && (significand & kIntegerBit) != 0 && significand != kIntegerBit;
  }
  [[nodiscard]] constexpr bool is_signaling_nan() const { return is_nan() && (significand & kQuietBit) == 0; }
  [[nodiscard]] constexpr bool is_denormal() const { return exponent() == 0 && significand != 0; }
  // A leading 0 where there should be a 1. The 80387 takes no such number; the 8087 and 80287 made them themselves.
  [[nodiscard]] constexpr bool is_unnormal() const { return exponent() != 0 && (significand & kIntegerBit) == 0; }

  [[nodiscard]] constexpr Float80 with_sign(bool negative) const {
    return {significand, static_cast<std::uint16_t>((sign_exponent & 0x7FFF) | sign_bit(negative))};
  }

private:
  static constexpr std::uint16_t sign_bit(bool negative) { return negative ? 0x8000 : 0; }
};

// The exceptions, as they lie in the status word and, as masks, in the control word.
enum ExceptionFlag : std::uint8_t {
  kInvalid = 0x01,
  kDenormal = 0x02,
  kZeroDivide = 0x04,
  kOverflow = 0x08,
  kUnderflow = 0x10,
  kPrecision = 0x20,
};

// In the order of the control word's RC field.
enum class Rounding : std::uint8_t { kNearest, kDown, kUp, kTowardZero };

// What an operation works under, and what it says of its result.
struct FloatContext {
  Rounding rounding = Rounding::kNearest;
  int precision = 64;        // bits of the result's significand: 24, 53 or 64
  std::uint8_t masks = 0x3F; // the exceptions that are masked
  // On the 8087 and 80287 every NaN is a signalling one, and unnormal numbers are numbers.
  bool old_numbers = false;
  bool denormal_operand = false; // it came from a narrower format, in which it was a denormal number

  std::uint8_t flags = 0;
  bool rounded_up = false; // the last rounding made the significand larger

  [[nodiscard]] bool unmasked(std::uint8_t exceptions) const { return (flags & ~masks & exceptions) != 0; }
};

Float80 add(Float80 a, Float80 b, FloatContext& context);
Float80 subtract(Float80 a, Float80 b, FloatContext& context);
Float80 multiply(Float80 a, Float80 b, FloatContext& context);
Float80 divide(Float80 a, Float80 b, FloatContext& context);
Float80 square_root(Float80 a, FloatContext& context);
Float80 round_to_integer(Float80 a, FloatContext& context);
// a times 2 to the power of b without its fraction.
Float80 scale(Float80 a, Float80 b, FloatContext& context);
// a's exponent; `significand` gets the rest, between 1 and 2.
Float80 extract(Float80 a, Float80& significand, FloatContext& context);

// FPREM and FPREM1: the remainder of a by b, or as far as one instruction gets.
struct Remainder {
  Float80 value;
  std::uint32_t quotient = 0; // its low bits, when complete
  bool complete = true;
};
Remainder partial_remainder(Float80 a, Float80 b, bool to_nearest, FloatContext& context);

enum class Order : std::uint8_t { kLess, kEqual, kGreater, kUnordered };
// `quiet` is FUCOM: only a signalling NaN is an invalid operand.
Order compare(Float80 a, Float80 b, bool quiet, FloatContext& context);

// An invalid operation if `a` is a signalling NaN, which becomes a quiet one.
Float80 make_quiet(Float80 a, FloatContext& context);

// (A signalling NaN stays one.)
Float80 from_float32(std::uint32_t bits, FloatContext& context);
Float80 from_float64(std::uint64_t bits, FloatContext& context);
Float80 from_integer(std::int64_t value);
// Ten bytes: eighteen decimal digits and a sign.
Float80 from_decimal(const std::uint8_t* bytes, FloatContext& context);

std::uint32_t to_float32(Float80 a, FloatContext& context);
std::uint64_t to_float64(Float80 a, FloatContext& context);
// To 16, 32 or 64 bits; what doesn't fit is an invalid operation and gives the most negative number.
std::int64_t to_integer(Float80 a, int bits, FloatContext& context);
void to_decimal(Float80 a, std::uint8_t* bytes, FloatContext& context);

// The transcendental instructions, on operands in their range (float80_functions.cpp).
Float80 sine(Float80 a, FloatContext& context);
Float80 cosine(Float80 a, FloatContext& context);
Float80 tangent(Float80 a, FloatContext& context);
Float80 arctangent(Float80 y, Float80 x, FloatContext& context); // of y / x, by quadrant
Float80 exponential(Float80 a, FloatContext& context);           // 2 to the power of a, less 1
Float80 logarithm(Float80 x, Float80 y, FloatContext& context);  // y times the logarithm of x to base 2
Float80 logarithm_plus_1(Float80 x, Float80 y, FloatContext& context);

} // namespace vitrine::devices::x87
