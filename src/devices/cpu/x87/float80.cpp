// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/x87/float80.h"

#include "devices/cpu/x87/float80_internal.h"

#include <algorithm>
#include <utility>

namespace vitrine::devices::x87 {

namespace {

constexpr int kSmallestExponent = -16382;
constexpr int kLargestExponent = 16383;
// An unmasked overflow or underflow gives a result with its exponent moved into the range by this.
constexpr int kExponentWrap = 24576;

struct Rounded {
  std::uint64_t significand = 0; // in the top bits
  bool carried = false;          // it became a power of two: the exponent is one more
  bool inexact = false;
  bool up = false;
};

// The top `bits` bits of a significand, rounded.
Rounded round_significand(UInt128 significand, int bits, bool negative, Rounding rounding) {
  const std::uint64_t unit = std::uint64_t{1} << (64 - bits);
  const std::uint64_t below = significand.high & (unit - 1);
  Rounded result;
  result.significand = significand.high & ~(unit - 1);
  result.inexact = (below | significand.low) != 0;
  if (!result.inexact) {
    return result;
  }
  switch (rounding) {
  case Rounding::kNearest: {
    const UInt128 rest{below, significand.low};
    const UInt128 half = bits == 64 ? UInt128{0, Float80::kIntegerBit} : UInt128{unit >> 1, 0};
    result.up = rest > half || (rest == half && (result.significand & unit) != 0);
    break;
  }
  case Rounding::kDown:
    result.up = negative;
    break;
  case Rounding::kUp:
    result.up = !negative;
    break;
  case Rounding::kTowardZero:
    break;
  }
  if (result.up) {
    result.significand += unit;
    if (result.significand == 0) {
      result.significand = Float80::kIntegerBit;
      result.carried = true;
    }
  }
  return result;
}

bool rounds_away_from_zero(bool negative, Rounding rounding) {
  return rounding == Rounding::kNearest || rounding == (negative ? Rounding::kDown : Rounding::kUp);
}

void note_rounding(const Rounded& rounded, FloatContext& context) {
  if (rounded.inexact) {
    context.flags |= kPrecision;
    context.rounded_up = rounded.up;
  }
}

// A result for memory in a narrower format: its bits without the sign. `exponent_bits` and `bits` (of the significand,
// with the leading 1) are the format's.
std::uint64_t narrow(Float80 a, int bits, int exponent_bits, FloatContext& context) {
  const int bias = (1 << (exponent_bits - 1)) - 1;
  const std::uint64_t all_exponent = ((std::uint64_t{1} << exponent_bits) - 1) << (bits - 1);
  if (a.is_unnormal() && !context.old_numbers) {
    context.flags |= kInvalid;
    return all_exponent | (std::uint64_t{1} << (bits - 2)); // (its caller adds the sign)
  }
  if (a.is_nan()) {
    if (a.is_signaling_nan()) {
      context.flags |= kInvalid;
    }
    return all_exponent | (((a.significand | Float80::kQuietBit) & ~Float80::kIntegerBit) >> (64 - bits));
  }
  if (a.is_infinity()) {
    return all_exponent;
  }
  if (a.is_zero()) {
    return 0;
  }
  const Wide wide = widen(a);
  Rounded rounded = round_significand(wide.significand, bits, wide.negative, context.rounding);
  const int exponent = wide.exponent + (rounded.carried ? 1 : 0);
  if (exponent > bias) {
    context.flags |= kOverflow;
    if (context.unmasked(kOverflow)) {
      return 0; // nothing is stored
    }
    context.flags |= kPrecision;
    const bool to_infinity = rounds_away_from_zero(wide.negative, context.rounding);
    context.rounded_up = to_infinity;
    return to_infinity ? all_exponent : all_exponent - 1;
  }
  if (exponent < 1 - bias) {
    if ((context.masks & kUnderflow) == 0) {
      context.flags |= kUnderflow;
      return 0;
    }
    rounded = round_significand(shift_right_sticky(wide.significand, 1 - bias - wide.exponent), bits, wide.negative,
                                context.rounding);
    if (rounded.inexact) {
      context.flags |= kUnderflow;
    }
    note_rounding(rounded, context);
    // The leading 1 of a number that has just become normal lands in the exponent field, as it should.
    return rounded.significand >> (64 - bits);
  }
  note_rounding(rounded, context);
  return (static_cast<std::uint64_t>(exponent + bias) << (bits - 1)) |
         ((rounded.significand & ~Float80::kIntegerBit) >> (64 - bits));
}

Float80 from_narrow(std::uint64_t fraction, int exponent, bool negative, int bits, int exponent_bits,
                    FloatContext& context) {
  const int bias = (1 << (exponent_bits - 1)) - 1;
  const std::uint64_t top = fraction << (64 - bits);
  if (exponent == (1 << exponent_bits) - 1) {
    if (fraction == 0) {
      return Float80::infinity(negative);
    }
    return Float80{top | Float80::kIntegerBit, 0x7FFF}.with_sign(negative);
  }
  if (exponent != 0) {
    return Float80{top | Float80::kIntegerBit, static_cast<std::uint16_t>(exponent - bias + Float80::kBias)}.with_sign(
        negative);
  }
  if (fraction == 0) {
    return Float80::zero(negative);
  }
  context.denormal_operand = true;
  const int shift = std::countl_zero(top);
  return Float80{top << shift, static_cast<std::uint16_t>(1 - bias + Float80::kBias - shift)}.with_sign(negative);
}

// Without its fraction, rounded as the context says: significand / 2^63 * 2^exponent as an integer. The value must be
// below 2^64.
std::uint64_t integer_part(const Wide& wide, Rounded& rounded, Rounding rounding) {
  if (wide.exponent >= 63) {
    rounded = {};
    return wide.significand.high;
  }
  // The integer's last bit goes to the last bit of the high half.
  rounded = round_significand(shift_right_sticky(wide.significand, 63 - wide.exponent), 64, wide.negative, rounding);
  return rounded.significand;
}

Float80 add_signed(Float80 a, Float80 b, FloatContext& context) {
  if (a.is_infinity() && b.is_infinity() && a.negative() != b.negative()) {
    return invalid(context);
  }
  if (stopped_by_denormal(a, b, context)) {
    return a;
  }
  if (a.is_infinity() || b.is_infinity()) {
    return a.is_infinity() ? a : b;
  }
  if (a.is_zero() && b.is_zero()) {
    return a.negative() == b.negative() ? a : Float80::zero(context.rounding == Rounding::kDown);
  }
  Wide larger = widen(a);
  Wide smaller = widen(b);
  if (larger.is_zero()) {
    std::swap(larger, smaller);
  }
  if (!smaller.is_zero()) {
    if (smaller.exponent > larger.exponent ||
        (smaller.exponent == larger.exponent && smaller.significand > larger.significand)) {
      std::swap(larger, smaller);
    }
    // One bit of room for the carry; the operands have 64 bits, so none is lost.
    const int distance = std::min(larger.exponent - smaller.exponent, 127);
    const UInt128 first = shift_right(larger.significand, 1);
    const UInt128 second = shift_right_sticky(smaller.significand, 1 + distance);
    larger.exponent += 1;
    if (larger.negative == smaller.negative) {
      larger.significand = first + second;
    } else {
      larger.significand = first - second;
      if (larger.is_zero()) {
        return Float80::zero(context.rounding == Rounding::kDown);
      }
    }
    larger.normalize();
  }
  return round(larger, context);
}

} // namespace

// ---- shared with the functions ----

Wide widen(Float80 a) {
  Wide wide;
  wide.negative = a.negative();
  wide.exponent = std::max(a.exponent(), 1) - Float80::kBias;
  wide.significand = {a.significand, 0};
  wide.normalize();
  return wide;
}

Float80 invalid(FloatContext& context) {
  context.flags |= kInvalid;
  return Float80::indefinite();
}

Float80 round(const Wide& wide, FloatContext& context) {
  const auto result = [&wide](const Rounded& rounded, int exponent) {
    return Float80{rounded.significand, static_cast<std::uint16_t>(exponent + Float80::kBias)}.with_sign(wide.negative);
  };
  Rounded rounded = round_significand(wide.significand, context.precision, wide.negative, context.rounding);
  const int exponent = wide.exponent + (rounded.carried ? 1 : 0);
  if (exponent > kLargestExponent) {
    context.flags |= kOverflow;
    if (context.unmasked(kOverflow)) {
      if (exponent - kExponentWrap > kLargestExponent) { // only FSCALE gets so far
        context.flags |= kPrecision;
        context.rounded_up = true;
        return Float80::infinity(wide.negative);
      }
      note_rounding(rounded, context);
      return result(rounded, exponent - kExponentWrap);
    }
    context.flags |= kPrecision;
    if (rounds_away_from_zero(wide.negative, context.rounding)) {
      context.rounded_up = true;
      return Float80::infinity(wide.negative);
    }
    context.rounded_up = false;
    rounded.significand = ~std::uint64_t{0} << (64 - context.precision);
    return result(rounded, kLargestExponent);
  }
  if (exponent < kSmallestExponent) {
    if ((context.masks & kUnderflow) == 0) {
      context.flags |= kUnderflow;
      if (exponent + kExponentWrap < kSmallestExponent) {
        context.flags |= kPrecision;
        return Float80::zero(wide.negative);
      }
      note_rounding(rounded, context);
      return result(rounded, exponent + kExponentWrap);
    }
    rounded = round_significand(shift_right_sticky(wide.significand, std::min(kSmallestExponent - wide.exponent, 128)),
                                context.precision, wide.negative, context.rounding);
    if (rounded.inexact) {
      context.flags |= kUnderflow;
    }
    note_rounding(rounded, context);
    // Rounded up to the smallest normal number, it is one.
    const bool normal = (rounded.significand & Float80::kIntegerBit) != 0;
    return Float80{rounded.significand, static_cast<std::uint16_t>(normal ? 1 : 0)}.with_sign(wide.negative);
  }
  note_rounding(rounded, context);
  return result(rounded, exponent);
}

bool special_operand(Float80 a, Float80& result, FloatContext& context) {
  return special_operands(a, a, result, context);
}

bool special_operands(Float80 a, Float80 b, Float80& result, FloatContext& context) {
  if (!context.old_numbers && (a.is_unnormal() || b.is_unnormal())) {
    result = invalid(context);
    return true;
  }
  if (a.is_nan() || b.is_nan()) {
    const bool signaling = a.is_signaling_nan() || b.is_signaling_nan();
    if (signaling || context.old_numbers) {
      context.flags |= kInvalid;
    }
    // Of two NaNs the quiet one, else the one with the larger significand, else the positive one.
    bool first = a.is_nan();
    if (a.is_nan() && b.is_nan()) {
      if (a.is_signaling_nan() != b.is_signaling_nan() && !context.old_numbers) {
        first = b.is_signaling_nan();
      } else if (a.significand != b.significand) {
        first = a.significand > b.significand;
      } else {
        first = !a.negative();
      }
    }
    result = first ? a : b;
    result.significand |= Float80::kQuietBit;
    return true;
  }
  return false;
}

bool stopped_by_denormal(Float80 a, Float80 b, FloatContext& context) {
  if (a.is_denormal() || b.is_denormal() || context.denormal_operand) {
    context.flags |= kDenormal;
  }
  return context.unmasked(kDenormal);
}

// ---- arithmetic ----

Float80 add(Float80 a, Float80 b, FloatContext& context) {
  Float80 result;
  if (special_operands(a, b, result, context)) {
    return result;
  }
  return add_signed(a, b, context);
}

Float80 subtract(Float80 a, Float80 b, FloatContext& context) {
  Float80 result;
  if (special_operands(a, b, result, context)) {
    return result;
  }
  return add_signed(a, b.with_sign(!b.negative()), context);
}

Float80 multiply(Float80 a, Float80 b, FloatContext& context) {
  Float80 result;
  if (special_operands(a, b, result, context)) {
    return result;
  }
  const bool negative = a.negative() != b.negative();
  if ((a.is_infinity() && b.is_zero()) || (a.is_zero() && b.is_infinity())) {
    return invalid(context);
  }
  if (stopped_by_denormal(a, b, context)) {
    return a;
  }
  if (a.is_infinity() || b.is_infinity()) {
    return Float80::infinity(negative);
  }
  const Wide first = widen(a);
  const Wide second = widen(b);
  if (first.is_zero() || second.is_zero()) {
    return Float80::zero(negative);
  }
  Wide product{negative, first.exponent + second.exponent + 1,
               multiply_whole(first.significand.high, second.significand.high)};
  product.normalize();
  return round(product, context);
}

Float80 divide(Float80 a, Float80 b, FloatContext& context) {
  Float80 result;
  if (special_operands(a, b, result, context)) {
    return result;
  }
  const bool negative = a.negative() != b.negative();
  if ((a.is_infinity() && b.is_infinity()) || (a.is_zero() && b.is_zero())) {
    return invalid(context);
  }
  if (b.is_zero() && !a.is_infinity()) {
    context.flags |= kZeroDivide;
    return Float80::infinity(negative);
  }
  if (stopped_by_denormal(a, b, context)) {
    return a;
  }
  if (a.is_infinity()) {
    return Float80::infinity(negative);
  }
  if (b.is_infinity()) {
    return Float80::zero(negative);
  }
  if (a.is_zero()) {
    return Float80::zero(negative);
  }
  const Wide dividend = widen(a);
  const Wide divisor = widen(b);
  constexpr int kQuotientBits = 68;
  UInt128 rest{0, dividend.significand.high};
  UInt128 quotient;
  for (int i = 0; i < kQuotientBits; ++i) {
    quotient = shift_left(quotient, 1);
    if (rest.high != 0 || rest.low >= divisor.significand.high) {
      rest = rest - UInt128{0, divisor.significand.high};
      quotient.low |= 1;
    }
    rest = shift_left(rest, 1);
  }
  Wide wide{negative, dividend.exponent - divisor.exponent, shift_left(quotient, 128 - kQuotientBits)};
  if (!rest.is_zero()) {
    wide.significand.low |= 1;
  }
  wide.normalize();
  return round(wide, context);
}

Float80 square_root(Float80 a, FloatContext& context) {
  Float80 result;
  if (special_operand(a, result, context)) {
    return result;
  }
  if (a.is_zero()) {
    return a;
  }
  if (a.negative()) {
    return invalid(context);
  }
  if (a.is_infinity() || stopped_by_denormal(a, a, context)) {
    return a;
  }
  // Two bits of the radicand for each bit of the root. It has two bits before its point.
  const Wide wide = widen(a);
  const int odd = wide.exponent & 1;
  UInt128 radicand = shift_right(wide.significand, 1 - odd);
  constexpr int kRootBits = 68;
  UInt128 root;
  UInt128 rest;
  for (int i = 0; i < kRootBits; ++i) {
    rest = shift_left(rest, 2) | (radicand.high >> 62);
    radicand = shift_left(radicand, 2);
    const UInt128 trial = shift_left(root, 2) | 1;
    root = shift_left(root, 1);
    if (rest >= trial) {
      rest = rest - trial;
      root.low |= 1;
    }
  }
  Wide answer{false, (wide.exponent - odd) / 2, shift_left(root, 128 - kRootBits)};
  if (!rest.is_zero()) {
    answer.significand.low |= 1;
  }
  return round(answer, context);
}

Float80 round_to_integer(Float80 a, FloatContext& context) {
  Float80 result;
  if (special_operand(a, result, context)) {
    return result;
  }
  if (stopped_by_denormal(a, a, context) || a.is_zero() || a.is_infinity() || a.exponent() >= Float80::kBias + 63) {
    return a;
  }
  Rounded rounded;
  const Wide wide = widen(a);
  const std::uint64_t value = integer_part(wide, rounded, context.rounding);
  note_rounding(rounded, context);
  if (value == 0) {
    return Float80::zero(a.negative());
  }
  if (rounded.carried) { // 2^63 can't come from below 2^63 with a carry out of 64 bits
    return a;
  }
  const int shift = std::countl_zero(value);
  return Float80{value << shift, static_cast<std::uint16_t>(Float80::kBias + 63 - shift)}.with_sign(a.negative());
}

Float80 scale(Float80 a, Float80 b, FloatContext& context) {
  Float80 result;
  if (special_operands(a, b, result, context)) {
    return result;
  }
  if (b.is_infinity() && (b.negative() ? a.is_infinity() : a.is_zero())) {
    return invalid(context);
  }
  if (stopped_by_denormal(a, b, context)) {
    return a;
  }
  if (b.is_infinity()) {
    return b.negative() ? Float80::zero(a.negative()) : Float80::infinity(a.negative());
  }
  if (a.is_zero() || a.is_infinity()) {
    return a;
  }
  Wide wide = widen(a);
  if (b.exponent() >= Float80::kBias) {
    constexpr int kFar = 0x10000; // out of the range from anywhere in it
    const int shift = b.exponent() - Float80::kBias;
    const int power = shift > 16 ? kFar : static_cast<int>(b.significand >> (63 - shift));
    wide.exponent += b.negative() ? -power : power;
  }
  const int precision = std::exchange(context.precision, 64);
  result = round(wide, context);
  context.precision = precision;
  return result;
}

Float80 extract(Float80 a, Float80& significand, FloatContext& context) {
  Float80 result;
  if (special_operand(a, result, context)) {
    significand = result;
    return result;
  }
  if (a.is_zero()) {
    context.flags |= kZeroDivide;
    significand = a;
    return Float80::infinity(true);
  }
  if (a.is_infinity()) {
    significand = a;
    return Float80::infinity(false);
  }
  if (stopped_by_denormal(a, a, context)) {
    significand = a;
    return a;
  }
  const Wide wide = widen(a);
  significand = Float80{wide.significand.high, Float80::kBias}.with_sign(a.negative());
  return from_integer(wide.exponent);
}

Remainder partial_remainder(Float80 a, Float80 b, bool to_nearest, FloatContext& context) {
  Remainder remainder;
  if (special_operands(a, b, remainder.value, context)) {
    return remainder;
  }
  if (a.is_infinity() || b.is_zero()) {
    remainder.value = invalid(context);
    return remainder;
  }
  if (stopped_by_denormal(a, b, context)) {
    remainder.value = a;
    return remainder;
  }
  if (a.is_zero() || b.is_infinity()) {
    remainder.value = a;
    if (a.is_denormal() && (a.significand & Float80::kIntegerBit) != 0) {
      remainder.value.sign_exponent |= 1; // a "pseudo-denormal" is written as the normal number it is
    }
    return remainder;
  }
  const Wide dividend = widen(a);
  const Wide divisor = widen(b);
  const int distance = dividend.exponent - divisor.exponent;
  Wide rest{a.negative(), divisor.exponent, {}};
  std::uint64_t quotient = 0;
  UInt128 value{0, dividend.significand.high};
  const UInt128 step{0, divisor.significand.high};
  // Below 0 the quotient is 0, or with FPREM1 perhaps 1.
  int quotient_bits = distance + 1;
  if (distance >= 64) {
    // 32 to 63 bits of the quotient at a time. (Bochs has this rule from Intel's chips; Intel only gives the range.)
    quotient_bits = ((distance & 31) | 32);
    rest.exponent += distance - quotient_bits;
    remainder.complete = false;
    ++quotient_bits;
  }
  for (int i = 0; i < quotient_bits; ++i) {
    if (i > 0) {
      value = shift_left(value, 1);
    }
    quotient <<= 1;
    if (value >= step) {
      value = value - step;
      quotient |= 1;
    }
  }
  if (distance < 0) {
    rest.exponent = dividend.exponent;
  }
  if (remainder.complete && to_nearest && distance >= -1) {
    // Compare the rest with half of the divisor.
    const UInt128 half = distance < 0 ? step : step;
    const UInt128 doubled = distance < 0 ? value : shift_left(value, 1);
    if (doubled > half || (doubled == half && (quotient & 1) != 0)) {
      ++quotient;
      const UInt128 whole = distance < 0 ? shift_left(step, 1) : step;
      value = whole - value;
      rest.negative = !rest.negative;
    }
  }
  remainder.quotient = static_cast<std::uint32_t>(quotient);
  if (value.is_zero()) {
    remainder.value = Float80::zero(a.negative());
    return remainder;
  }
  rest.significand = shift_left(value, 64);
  rest.normalize();
  if (value.high != 0) { // (the rest is below twice the divisor: 65 bits at most)
    rest.significand = shift_left(value, value.leading_zeros());
    rest.exponent += 64 - value.leading_zeros();
  }
  const int precision = std::exchange(context.precision, 64);
  remainder.value = round(rest, context);
  context.precision = precision;
  return remainder;
}

Order compare(Float80 a, Float80 b, bool quiet, FloatContext& context) {
  if (!context.old_numbers && (a.is_unnormal() || b.is_unnormal())) {
    context.flags |= kInvalid;
    return Order::kUnordered;
  }
  if (a.is_nan() || b.is_nan()) {
    if (!quiet || a.is_signaling_nan() || b.is_signaling_nan()) {
      context.flags |= kInvalid;
    }
    return Order::kUnordered;
  }
  static_cast<void>(stopped_by_denormal(a, b, context));
  const auto order = [](bool less) { return less ? Order::kLess : Order::kGreater; };
  const Wide first = widen(a);
  const Wide second = widen(b);
  if (first.is_zero() || second.is_zero()) {
    if (first.is_zero() && second.is_zero()) {
      return Order::kEqual;
    }
    return first.is_zero() ? order(!second.negative) : order(first.negative);
  }
  if (first.negative != second.negative) {
    return order(first.negative);
  }
  if (first.exponent != second.exponent) {
    return order((first.exponent < second.exponent) != first.negative);
  }
  if (first.significand == second.significand) {
    return Order::kEqual;
  }
  return order((first.significand < second.significand) != first.negative);
}

// ---- conversions ----

Float80 make_quiet(Float80 a, FloatContext& context) {
  if (a.is_signaling_nan()) {
    context.flags |= kInvalid;
    a.significand |= Float80::kQuietBit;
  }
  return a;
}

Float80 from_float32(std::uint32_t bits, FloatContext& context) {
  return from_narrow(bits & 0x7FFFFF, static_cast<int>((bits >> 23) & 0xFF), (bits >> 31) != 0, 24, 8, context);
}

Float80 from_float64(std::uint64_t bits, FloatContext& context) {
  return from_narrow(bits & 0xFFFFFFFFFFFFF, static_cast<int>((bits >> 52) & 0x7FF), (bits >> 63) != 0, 53, 11,
                     context);
}

Float80 from_integer(std::int64_t value) {
  if (value == 0) {
    return Float80::zero();
  }
  const bool negative = value < 0;
  const std::uint64_t magnitude = negative ? ~static_cast<std::uint64_t>(value) + 1 : static_cast<std::uint64_t>(value);
  const int shift = std::countl_zero(magnitude);
  return Float80{magnitude << shift, static_cast<std::uint16_t>(Float80::kBias + 63 - shift)}.with_sign(negative);
}

Float80 from_decimal(const std::uint8_t* bytes, FloatContext&) {
  std::int64_t value = 0;
  for (int i = 8; i >= 0; --i) {
    value = value * 100 + (bytes[i] >> 4) * 10 + (bytes[i] & 15);
  }
  return from_integer(value).with_sign((bytes[9] & 0x80) != 0);
}

std::uint32_t to_float32(Float80 a, FloatContext& context) {
  const bool negative = a.negative() || (a.is_unnormal() && !context.old_numbers);
  return static_cast<std::uint32_t>(narrow(a, 24, 8, context)) | (negative ? 0x80000000U : 0U);
}

std::uint64_t to_float64(Float80 a, FloatContext& context) {
  const bool negative = a.negative() || (a.is_unnormal() && !context.old_numbers);
  return narrow(a, 53, 11, context) | (negative ? Float80::kIntegerBit : 0U);
}

std::int64_t to_integer(Float80 a, int bits, FloatContext& context) {
  const std::uint64_t indefinite = std::uint64_t{1} << (bits - 1);
  const auto negate = [](std::uint64_t value) { return static_cast<std::int64_t>(~value + 1); };
  if (a.is_zero()) {
    return 0;
  }
  const bool unusable = a.exponent() == 0x7FFF || (a.is_unnormal() && !context.old_numbers);
  if (!unusable) {
    const Wide wide = widen(a);
    if (wide.exponent < bits) {
      Rounded rounded;
      const std::uint64_t value = integer_part(wide, rounded, context.rounding);
      const std::uint64_t limit = wide.negative ? indefinite : indefinite - 1;
      if (!rounded.carried && value <= limit) {
        note_rounding(rounded, context);
        return wide.negative ? negate(value) : static_cast<std::int64_t>(value);
      }
    }
  }
  context.flags |= kInvalid;
  return negate(indefinite);
}

void to_decimal(Float80 a, std::uint8_t* bytes, FloatContext& context) {
  constexpr std::uint64_t kLimit = 1'000'000'000'000'000'000; // nineteen digits
  std::uint64_t value = 0;
  bool usable = a.exponent() != 0x7FFF && (!a.is_unnormal() || context.old_numbers);
  if (usable && !a.is_zero()) {
    const Wide wide = widen(a);
    usable = wide.exponent < 63;
    if (usable) {
      Rounded rounded;
      value = integer_part(wide, rounded, context.rounding);
      usable = value < kLimit;
      if (usable) {
        note_rounding(rounded, context);
      }
    }
  }
  if (!usable) { // the "packed decimal indefinite"
    context.flags |= kInvalid;
    std::fill(bytes, bytes + 7, std::uint8_t{0});
    bytes[7] = 0xC0;
    bytes[8] = bytes[9] = 0xFF;
    return;
  }
  for (int i = 0; i < 9; ++i) {
    const auto digits = static_cast<std::uint32_t>(value % 100);
    value /= 100;
    bytes[i] = static_cast<std::uint8_t>((digits / 10) << 4 | digits % 10);
  }
  bytes[9] = a.negative() ? 0x80 : 0x00;
}

} // namespace vitrine::devices::x87
