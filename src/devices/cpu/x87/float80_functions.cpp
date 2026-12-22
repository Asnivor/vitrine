// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The transcendental functions, by power series in 128 bits, then rounded once. Their errors are far below the last bit
// of the result, so this is the correctly rounded number but for the rarest ties. The real chips are within a unit of
// the last bit of that. The series and the reductions are the ordinary ones; nothing here is ported.

#include "devices/cpu/x87/float80.h"
#include "devices/cpu/x87/float80_internal.h"

#include <algorithm>
#include <array>
#include <utility>

namespace vitrine::devices::x87 {

namespace {

constexpr Wide kOne = {false, 0, {0x8000000000000000, 0}};
constexpr Wide kPi = {false, 1, {0xC90FDAA22168C234, 0xC4C6628B80DC1CD1}};
constexpr Wide kHalfPi = {false, 0, {0xC90FDAA22168C234, 0xC4C6628B80DC1CD1}};
constexpr Wide kQuarterPi = {false, -1, {0xC90FDAA22168C234, 0xC4C6628B80DC1CD1}};
constexpr Wide kLn2 = {false, -1, {0xB17217F7D1CF79AB, 0xC9E3B39803F2F6AF}};
constexpr Wide kTwoOverLn2 = {false, 1, {0xB8AA3B295C17F0BB, 0xBE87FED0691D3E89}};
constexpr std::uint64_t kSquareRootOf2 = 0xB504F333F9DE6484; // times 2^63

// The arctangents of 1/8 to 8/8.
constexpr std::array<Wide, 8> kArctangents = {{
    {false, -4, {0xFEADD4D5617B6E32, 0xC897989F3E888EF8}},
    {false, -3, {0xFADBAFC96406EB15, 0x6DC79EF5F7A217E6}},
    {false, -2, {0xB7B0CA0F26F78473, 0x8AA32122DCFE4483}},
    {false, -2, {0xED63382B0DDA7B45, 0x6FE445ECBC3A8D03}},
    {false, -1, {0x8F005D5EF7F59F9B, 0x5C835E1665C43748}},
    {false, -1, {0xA4BC7D1934F70924, 0x19A87F2A457DAC9F}},
    {false, -1, {0xB8053E2BC2319E73, 0xCB2DA55210A4443D}},
    {false, -1, {0xC90FDAA22168C234, 0xC4C6628B80DC1CD1}},
}};

Wide negate(Wide a) {
  a.negative = !a.negative;
  return a;
}

Wide multiply(const Wide& a, const Wide& b) {
  if (a.is_zero() || b.is_zero()) {
    return {};
  }
  const UInt128 high = multiply_whole(a.significand.high, b.significand.high);
  const UInt128 middle1 = multiply_whole(a.significand.high, b.significand.low);
  const UInt128 middle2 = multiply_whole(a.significand.low, b.significand.high);
  Wide product{a.negative != b.negative, a.exponent + b.exponent + 1,
               high + UInt128{0, middle1.high} + UInt128{0, middle2.high}};
  product.normalize();
  return product;
}

Wide add(const Wide& a, const Wide& b) {
  if (a.is_zero() || b.is_zero()) {
    return a.is_zero() ? b : a;
  }
  const bool a_first = a.exponent > b.exponent || (a.exponent == b.exponent && a.significand >= b.significand);
  Wide larger = a_first ? a : b;
  const Wide& smaller = a_first ? b : a;
  const int distance = std::min(larger.exponent - smaller.exponent, 127);
  if (larger.negative == smaller.negative) {
    larger.significand = shift_right(larger.significand, 1) + shift_right(smaller.significand, distance + 1);
    larger.exponent += 1;
  } else {
    larger.significand = larger.significand - shift_right(smaller.significand, distance);
  }
  larger.normalize();
  return larger;
}

Wide subtract(const Wide& a, const Wide& b) { return add(a, negate(b)); }

// By a number below 2^32.
Wide divide(Wide a, std::uint32_t divisor) {
  std::uint64_t rest = 0;
  UInt128 quotient;
  for (int shift = 96; shift >= 0; shift -= 32) {
    const auto part = static_cast<std::uint32_t>(shift_right(a.significand, shift).low);
    const std::uint64_t dividend = (rest << 32) | part;
    quotient = shift_left(quotient, 32) | (dividend / divisor);
    rest = dividend % divisor;
  }
  a.significand = quotient;
  a.normalize();
  return a;
}

Wide divide(const Wide& a, const Wide& b) {
  if (a.is_zero()) {
    return {};
  }
  UInt128 rest = shift_right(a.significand, 1);
  const UInt128 divisor = shift_right(b.significand, 1);
  Wide quotient{a.negative != b.negative, a.exponent - b.exponent, {}};
  for (int i = 0; i < 128; ++i) {
    quotient.significand = shift_left(quotient.significand, 1);
    if (rest >= divisor) {
      rest = rest - divisor;
      quotient.significand.low |= 1;
    }
    rest = shift_left(rest, 1);
  }
  quotient.normalize();
  return quotient;
}

// To the full 64 bits, whatever the control word's precision. These results are never exact.
Float80 finish(Wide wide, FloatContext& context) {
  if (wide.is_zero()) {
    return Float80::zero(wide.negative);
  }
  wide.significand.low |= 1;
  const int precision = std::exchange(context.precision, 64);
  const Float80 result = round(wide, context);
  context.precision = precision;
  return result;
}

// 1 - z / (first * (first + 1)) * (1 - z / ((first + 2) * (first + 3)) * ...
Wide alternating_series(const Wide& square, int first) {
  constexpr int kTerms = 15;
  Wide sum = kOne;
  for (int i = kTerms - 1; i >= 0; --i) {
    const auto k = static_cast<std::uint32_t>(first + 2 * i);
    sum = subtract(kOne, divide(multiply(square, sum), k * (k + 1)));
  }
  return sum;
}

Wide small_sine(const Wide& a) { return multiply(a, alternating_series(multiply(a, a), 2)); }
Wide small_cosine(const Wide& a) { return alternating_series(multiply(a, a), 1); }

// An angle as a number of quarter turns and an acute angle, which is below an eighth of a turn. `mirrored`: it is
// counted back from the end of the quarter.
struct Angle {
  int quarter = 0;
  bool mirrored = false;
  Wide acute;
};

Angle reduce(Float80 a) {
  // Intel's manual says that pi has 66 bits in there; it matters for large operands.
  constexpr UInt128 kHalfTurnBits = {0xC, 0x90FDAA22168C234C}; // pi / 2 times 2^67
  const Wide wide = widen(a);
  Angle angle;
  angle.acute = wide;
  angle.acute.negative = false;
  if (wide.exponent < -1) {
    return angle;
  }
  UInt128 value = shift_right(wide.significand, 60); // times 2^67, but for the exponent
  std::uint32_t quotient = 0;
  int exponent = wide.exponent;
  if (exponent < 0) {
    value = shift_right(wide.significand, 60 - exponent);
    exponent = 0;
  }
  for (int i = 0; i <= exponent; ++i) {
    if (i > 0) {
      value = shift_left(value, 1);
    }
    quotient <<= 1;
    if (value >= kHalfTurnBits) {
      value = value - kHalfTurnBits;
      quotient |= 1;
    }
  }
  if (shift_left(value, 1) > kHalfTurnBits) {
    value = kHalfTurnBits - value;
    angle.mirrored = true;
  }
  angle.quarter = static_cast<int>(quotient & 3);
  angle.acute = {false, 60, value};
  angle.acute.normalize();
  return angle;
}

Wide sine_of(const Angle& angle) {
  const bool cosine = ((angle.quarter & 1) != 0) != angle.mirrored;
  Wide result = cosine ? small_cosine(angle.acute) : small_sine(angle.acute);
  result.negative = angle.quarter >= 2;
  return result;
}

Wide cosine_of(const Angle& angle) {
  const bool sine = ((angle.quarter & 1) != 0) != angle.mirrored;
  Wide result = sine ? small_sine(angle.acute) : small_cosine(angle.acute);
  result.negative = angle.quarter == 1 || angle.quarter == 2;
  return result;
}

// Of a number between 0 and 1.
Wide small_arctangent(const Wide& a) {
  // a = tan(b + c) with tan(b) an eighth, two eighths...
  const int eighths =
      a.exponent < -4 ? 0 : static_cast<int>((shift_right(a.significand, 123 - a.exponent).low + 1) / 2);
  Wide rest = a;
  if (eighths != 0) {
    Wide center{false, 127 - 3, {0, static_cast<std::uint64_t>(eighths)}};
    center.normalize();
    rest = divide(subtract(a, center), add(kOne, multiply(a, center)));
  }
  const Wide square = multiply(rest, rest);
  constexpr int kTerms = 17;
  Wide sum;
  for (int i = kTerms - 1; i >= 0; --i) {
    sum = subtract(divide(kOne, static_cast<std::uint32_t>(2 * i + 1)), multiply(square, sum));
  }
  const Wide result = multiply(rest, sum);
  return eighths == 0 ? result : add(kArctangents[static_cast<std::size_t>(eighths - 1)], result);
}

// 2 / ln 2 times the inverse hyperbolic tangent, which is the logarithm to base 2 of (1 + a) / (1 - a).
Wide logarithm_series(const Wide& a) {
  const Wide square = multiply(a, a);
  constexpr int kTerms = 27;
  Wide sum;
  for (int i = kTerms - 1; i >= 0; --i) {
    sum = add(divide(kOne, static_cast<std::uint32_t>(2 * i + 1)), multiply(square, sum));
  }
  return multiply(kTwoOverLn2, multiply(a, sum));
}

} // namespace

Float80 sine(Float80 a, FloatContext& context) {
  Float80 result;
  if (special_operand(a, result, context)) {
    return result;
  }
  if (a.is_infinity()) {
    return invalid(context);
  }
  if (a.is_zero() || stopped_by_denormal(a, a, context)) {
    return a;
  }
  Wide wide = sine_of(reduce(a));
  wide.negative = wide.negative != a.negative();
  return finish(wide, context);
}

Float80 cosine(Float80 a, FloatContext& context) {
  Float80 result;
  if (special_operand(a, result, context)) {
    return result;
  }
  if (a.is_infinity()) {
    return invalid(context);
  }
  if (stopped_by_denormal(a, a, context)) {
    return a;
  }
  return a.is_zero() ? Float80::one() : finish(cosine_of(reduce(a)), context);
}

Float80 tangent(Float80 a, FloatContext& context) {
  Float80 result;
  if (special_operand(a, result, context)) {
    return result;
  }
  if (a.is_infinity()) {
    return invalid(context);
  }
  if (a.is_zero() || stopped_by_denormal(a, a, context)) {
    return a;
  }
  const Angle angle = reduce(a);
  Wide wide = divide(sine_of(angle), cosine_of(angle));
  wide.negative = wide.negative != a.negative();
  return finish(wide, context);
}

Float80 arctangent(Float80 y, Float80 x, FloatContext& context) {
  Float80 result;
  if (special_operands(y, x, result, context)) {
    return result;
  }
  if (stopped_by_denormal(y, x, context)) {
    return y;
  }
  const auto answer = [&](Wide wide) {
    wide.negative = y.negative();
    return finish(wide, context);
  };
  if (y.is_infinity()) {
    if (!x.is_infinity()) {
      return answer(kHalfPi);
    }
    return answer(x.negative() ? add(kHalfPi, kQuarterPi) : kQuarterPi);
  }
  if (y.is_zero() || x.is_infinity()) {
    return x.negative() ? answer(kPi) : Float80::zero(y.negative());
  }
  if (x.is_zero()) {
    return answer(kHalfPi);
  }
  Wide height = widen(y);
  Wide width = widen(x);
  height.negative = width.negative = false;
  const bool steep =
      height.exponent > width.exponent || (height.exponent == width.exponent && height.significand > width.significand);
  Wide angle = small_arctangent(steep ? divide(width, height) : divide(height, width));
  if (steep) {
    angle = x.negative() ? add(kHalfPi, angle) : subtract(kHalfPi, angle);
  } else if (x.negative()) {
    angle = subtract(kPi, angle);
  }
  return answer(angle);
}

Float80 exponential(Float80 a, FloatContext& context) {
  Float80 result;
  if (special_operand(a, result, context)) {
    return result;
  }
  if (a.is_infinity()) {
    return a.negative() ? Float80::one().with_sign(true) : a;
  }
  if (a.is_zero() || stopped_by_denormal(a, a, context)) {
    return a;
  }
  if (a.exponent() >= Float80::kBias) {
    // Outside -1 to 1 the result is undefined; at the ends it is exact.
    const bool half = a.negative() && a.exponent() == Float80::kBias && a.significand == Float80::kIntegerBit;
    return half ? Float80{Float80::kIntegerBit, Float80::kBias - 1}.with_sign(true) : a;
  }
  const Wide power = multiply(widen(a), kLn2);
  constexpr std::uint32_t kTerms = 34;
  Wide sum = kOne;
  for (std::uint32_t k = kTerms; k >= 2; --k) {
    sum = add(kOne, divide(multiply(power, sum), k));
  }
  return finish(multiply(power, sum), context);
}

Float80 logarithm(Float80 x, Float80 y, FloatContext& context) {
  Float80 result;
  if (special_operands(x, y, result, context)) {
    return result;
  }
  const bool is_one = x == Float80::one();
  const bool below_one = x.exponent() < Float80::kBias;
  if ((x.negative() && !x.is_zero()) || (x.is_zero() && y.is_zero()) || (x.is_infinity() && y.is_zero()) ||
      (y.is_infinity() && is_one)) {
    return invalid(context);
  }
  if (x.is_zero()) {
    if (!y.is_infinity()) {
      context.flags |= kZeroDivide;
    }
    return Float80::infinity(!y.negative());
  }
  if (stopped_by_denormal(x, y, context)) {
    return y;
  }
  if (x.is_infinity() || y.is_infinity()) {
    return Float80::infinity(y.negative() != below_one);
  }
  if (y.is_zero() || is_one) {
    return Float80::zero(y.negative() != below_one);
  }
  Wide wide = widen(x);
  int power = wide.exponent;
  wide.exponent = 0;
  if (wide.significand.high > kSquareRootOf2) {
    wide.exponent = -1;
    ++power;
  }
  Wide whole{power < 0, 127, {0, static_cast<std::uint64_t>(power < 0 ? -power : power)}};
  whole.normalize();
  const Wide less_one = subtract(wide, kOne);
  if (less_one.is_zero()) { // a power of two: exact but for the multiplication
    const int precision = std::exchange(context.precision, 64);
    result = round(multiply(whole, widen(y)), context);
    context.precision = precision;
    context.flags |= kPrecision; // set all the same
    return result;
  }
  const Wide logarithm = add(whole, logarithm_series(divide(less_one, add(wide, kOne))));
  return finish(multiply(logarithm, widen(y)), context);
}

Float80 logarithm_plus_1(Float80 x, Float80 y, FloatContext& context) {
  Float80 result;
  if (special_operands(x, y, result, context)) {
    return result;
  }
  if ((x.is_zero() && y.is_infinity()) || (x.is_infinity() && (y.is_zero() || x.negative()))) {
    return invalid(context);
  }
  if (stopped_by_denormal(x, y, context)) {
    return y;
  }
  if (x.is_infinity() || y.is_infinity()) {
    return Float80::infinity(x.negative() != y.negative());
  }
  if (x.is_zero() || y.is_zero()) {
    return Float80::zero(x.negative() != y.negative());
  }
  const Wide wide = widen(x);
  if (wide.negative && wide.exponent >= 0) {
    return x; // the logarithm of 0 or less; undefined
  }
  const Wide two{false, 1, kOne.significand};
  return finish(multiply(logarithm_series(divide(wide, add(two, wide))), widen(y)), context);
}

} // namespace vitrine::devices::x87
