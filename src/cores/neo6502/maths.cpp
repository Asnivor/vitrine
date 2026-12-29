// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023 Paul Scott Robson and the other authors of the Neo6502 firmware (MIT)
// Copyright (c) 2014-2019 Marco Paland (MIT), for how numbers are printed
//
// Derived from: neo6502-firmware @ a0bc7c9592 core/firmware/common/sources/interface/maths.cpp
//               and Marco Paland's printf, as in the Raspberry Pi Pico SDK's src/rp2_common/pico_printf/printf.c

#include "cores/neo6502/maths.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <numbers>

namespace vitrine::neo6502 {

namespace {

using std::numbers::pi;

// Halves of pi: exact enough for angles of some millions
constexpr double kHalfPiHigh = 1.5707963267341256;
constexpr double kHalfPiLow = 6.077100506506192e-11;

double small_sine(double x) {
  const double square = x * x;
  double term = x;
  double sum = x;
  for (int n = 3; n <= 19; n += 2) {
    term *= -square / (n * (n - 1));
    sum += term;
  }
  return sum;
}

double small_cosine(double x) {
  const double square = x * x;
  double term = 1;
  double sum = 1;
  for (int n = 2; n <= 18; n += 2) {
    term *= -square / (n * (n - 1));
    sum += term;
  }
  return sum;
}

// The sine, `quarters` quarter turns on.
double turned_sine(double angle, int quarters) {
  if (!std::isfinite(angle)) {
    return std::numeric_limits<double>::quiet_NaN();
  }
  if (std::abs(angle) > 1e6) {
    angle = std::fmod(angle, 2 * pi);
  }
  const double turns = std::floor(angle / (pi / 2) + 0.5);
  const double rest = (angle - turns * kHalfPiHigh) - turns * kHalfPiLow;
  quarters = (quarters + static_cast<int>(turns)) & 3;
  const double value = (quarters & 1) != 0 ? small_cosine(rest) : small_sine(rest);
  return (quarters & 2) != 0 ? -value : value;
}

} // namespace

double sine(double angle) { return turned_sine(angle, 0); }
double cosine(double angle) { return turned_sine(angle, 1); }

double arctangent(double value) {
  if (std::isnan(value)) {
    return value;
  }
  if (std::abs(value) > 1) {
    const double rest = arctangent(1 / value);
    return value > 0 ? pi / 2 - rest : -pi / 2 - rest;
  }
  double x = value;
  for (int i = 0; i < 2; ++i) { // each halves the angle
    x = x / (1 + std::sqrt(1 + x * x));
  }
  const double square = x * x;
  double term = x;
  double sum = x;
  for (int n = 3; n <= 25; n += 2) {
    term *= -square;
    sum += term / n;
  }
  return sum * 4;
}

double arctangent2(double y, double x) {
  if (x > 0) {
    return arctangent(y / x);
  }
  if (x < 0) {
    return arctangent(y / x) + (std::signbit(y) ? -pi : pi);
  }
  if (y == 0) {
    return std::signbit(x) ? std::copysign(pi, y) : y;
  }
  return y > 0 ? pi / 2 : y < 0 ? -pi / 2 : y;
}

double exponential(double value) {
  if (std::isnan(value)) {
    return value;
  }
  if (value > 700) {
    return std::numeric_limits<double>::infinity();
  }
  if (value < -740) {
    return 0;
  }
  constexpr double kLn2High = 0.693147180369123816490;
  constexpr double kLn2Low = 1.90821492927058770002e-10;
  const double doublings = std::floor(value / std::numbers::ln2 + 0.5);
  const double rest = (value - doublings * kLn2High) - doublings * kLn2Low;
  double term = 1;
  double sum = 1;
  for (int n = 1; n <= 16; ++n) {
    term *= rest / n;
    sum += term;
  }
  return std::ldexp(sum, static_cast<int>(doublings));
}

double logarithm(double value) {
  if (std::isnan(value) || value < 0) {
    return std::numeric_limits<double>::quiet_NaN();
  }
  if (value == 0) {
    return -std::numeric_limits<double>::infinity();
  }
  if (std::isinf(value)) {
    return value;
  }
  int exponent = 0;
  double part = std::frexp(value, &exponent);
  if (part < std::numbers::sqrt2 / 2) {
    part *= 2;
    --exponent;
  }
  const double x = (part - 1) / (part + 1);
  const double square = x * x;
  double term = x;
  double sum = x;
  for (int n = 3; n <= 25; n += 2) {
    term *= square;
    sum += term / n;
  }
  return 2 * sum + exponent * std::numbers::ln2;
}

double power(double base, double exponent) {
  if (exponent == 0) {
    return 1;
  }
  const bool whole = std::floor(exponent) == exponent;
  const bool odd = whole && std::fmod(exponent, 2) != 0;
  if (base == 0) {
    const double nothing = exponent > 0 ? 0 : std::numeric_limits<double>::infinity();
    return odd ? std::copysign(nothing, base) : nothing;
  }
  if (base < 0 && !whole) {
    return std::numeric_limits<double>::quiet_NaN();
  }
  const double size = exponential(exponent * logarithm(std::abs(base)));
  return base < 0 && odd ? -size : size;
}

std::int32_t to_int(double value) {
  if (std::isnan(value)) {
    return 0;
  }
  if (value >= 2147483647.0) {
    return std::numeric_limits<std::int32_t>::max();
  }
  if (value <= -2147483648.0) {
    return std::numeric_limits<std::int32_t>::min();
  }
  return static_cast<std::int32_t>(value);
}

namespace {

void append(NumberText& text, std::string_view letters) {
  for (const char letter : letters) {
    text.letters[text.length++] = letter;
  }
}

void append_digits(NumberText& text, std::uint32_t value, int least) {
  std::array<char, 10> digits{};
  int count = 0;
  do {
    digits[static_cast<std::size_t>(count++)] = static_cast<char>('0' + value % 10);
    value /= 10;
  } while (value != 0);
  for (int i = count; i < least; ++i) {
    text.letters[text.length++] = '0';
  }
  while (count > 0) {
    text.letters[text.length++] = digits[static_cast<std::size_t>(--count)];
  }
}

void append_fixed(NumberText& text, double value) {
  constexpr double kPlaces = 1e6;
  if (value < 0) {
    append(text, "-");
    value = -value;
  }
  auto whole = static_cast<std::uint32_t>(value);
  const double scaled = (value - whole) * kPlaces;
  auto fraction = static_cast<std::uint32_t>(scaled);
  const double rest = scaled - fraction;
  if (rest > 0.5) {
    if (++fraction >= static_cast<std::uint32_t>(kPlaces)) {
      fraction = 0;
      ++whole;
    }
  } else if (rest == 0.5 && (fraction == 0 || (fraction & 1) != 0)) {
    ++fraction;
  }
  append_digits(text, whole, 1);
  append(text, ".");
  append_digits(text, fraction, 6);
}

void append_with_power(NumberText& text, double value) {
  const bool negative = value < 0;
  value = std::abs(value);
  // The power of ten by David Gay's estimate, and ten to that power.
  const auto bits = std::bit_cast<std::uint64_t>(value);
  int two = static_cast<int>(bits >> 52 & 0x7FF) - 1023;
  const double part = std::bit_cast<double>((bits & ((std::uint64_t{1} << 52) - 1)) | std::uint64_t{1023} << 52);
  int ten = static_cast<int>(0.1760912590558 + two * 0.301029995663981 + (part - 1.5) * 0.289529654602168);
  two = static_cast<int>(ten * 3.321928094887362 + 0.5);
  const double z = ten * 2.302585092994046 - two * 0.6931471805599453;
  const double square = z * z;
  double scale = std::bit_cast<double>(static_cast<std::uint64_t>(two + 1023) << 52);
  scale *= 1 + 2 * z / (2 - z + (square / (6 + (square / (10 + square / 14)))));
  if (value < scale) {
    --ten;
    scale /= 10;
  }
  if (ten != 0) {
    value /= scale;
  }
  append_fixed(text, negative ? -value : value);
  append(text, ten < 0 ? "e-" : "e+");
  append_digits(text, static_cast<std::uint32_t>(std::abs(ten)), 2);
}

} // namespace

NumberText print_float(float value) {
  constexpr double kLargest = 1e9;
  NumberText text;
  if (std::isnan(value)) {
    append(text, "nan");
  } else if (std::isinf(value)) {
    append(text, value < 0 ? "-inf" : "inf");
  } else if (std::abs(static_cast<double>(value)) > kLargest) {
    append_with_power(text, value);
  } else {
    append_fixed(text, value);
  }
  return text;
}

float Maths::Number::as_float() const {
  return is_float ? std::bit_cast<float>(bits) : static_cast<float>(static_cast<std::int32_t>(bits));
}

std::int32_t Maths::Number::as_int() const {
  return is_float ? to_int(std::bit_cast<float>(bits)) : static_cast<std::int32_t>(bits);
}

void Maths::reset() {
  first_ = step_ = 0;
  degrees_ = true;
  random_ = 1;
}

void Maths::sync_state(emu::StateArchive& s) {
  s.sync("degrees", degrees_);
  s.sync("random", random_);
}

Maths::Number Maths::read(int at) const {
  Number number;
  number.is_float = (memory_.read(at) & 0x40) != 0;
  for (int i = 4; i > 0; --i) {
    number.bits = number.bits << 8 | memory_.read(at + step_ * i);
  }
  return number;
}

void Maths::put(std::int32_t value) {
  const auto bits = static_cast<std::uint32_t>(value);
  memory_.write(first_, 0);
  for (int i = 0; i < 4; ++i) {
    memory_.write(first_ + step_ * (i + 1), static_cast<std::uint8_t>(bits >> i * 8));
  }
}

void Maths::put(float value) {
  put(static_cast<std::int32_t>(std::isnan(value) ? 0x7FC00000u : std::bit_cast<std::uint32_t>(value)));
  memory_.write(first_, 0x40);
}

float Maths::angle_in(float value) const { return degrees_ ? static_cast<float>(value * pi / 180) : value; }

float Maths::angle_out(double value) const {
  const auto angle = static_cast<float>(value);
  return degrees_ ? static_cast<float>(angle * 180.0 / pi) : angle;
}

// Newlib's rand().
std::uint32_t Maths::random() {
  random_ = random_ * 6364136223846793005u + 1;
  return static_cast<std::uint32_t>(random_ >> 32 & 0x7FFFFFFF);
}

std::uint8_t Maths::call(int function, int parameters) {
  first_ = memory_.word(parameters);
  step_ = memory_.read(parameters + 2);
  const Number a = read(first_);
  const Number b = read(first_ + 1);
  const bool floats = a.is_float || b.is_float;
  const auto wrap = [](std::uint32_t value) { return static_cast<std::int32_t>(value); };
  const auto ua = static_cast<std::uint32_t>(a.as_int());
  const auto ub = static_cast<std::uint32_t>(b.as_int());
  switch (function) {
  case 0:
    floats ? put(a.as_float() + b.as_float()) : put(wrap(ua + ub));
    break;
  case 1:
    floats ? put(a.as_float() - b.as_float()) : put(wrap(ua - ub));
    break;
  case 2:
    floats ? put(a.as_float() * b.as_float()) : put(wrap(ua * ub));
    break;
  case 3:
    if (b.as_float() == 0) {
      return 1;
    }
    put(a.as_float() / b.as_float());
    break;
  case 4:
    if (ub == 0) {
      return 1;
    }
    put(ub == 0xFFFFFFFF ? wrap(0 - ua) : a.as_int() / b.as_int());
    break;
  case 5: {
    if (ub == 0) {
      return 1;
    }
    const std::int64_t left = std::abs(static_cast<std::int64_t>(a.as_int()));
    put(static_cast<std::int32_t>(left % std::abs(static_cast<std::int64_t>(b.as_int()))));
    break;
  }
  case 6: {
    std::uint8_t result = 0;
    if (floats) {
      // Numbers nearly the same count as the same.
      const float left = a.as_float();
      const float right = b.as_float();
      const float least = (std::abs(left) + std::abs(right)) * 0.0000001F;
      if (std::abs(left - right) >= least) {
        result = left < right ? 0xFF : 0x01;
      }
    } else if (ua != ub) {
      result = a.as_int() < b.as_int() ? 0xFF : 0x01;
    }
    memory_.write(parameters, result);
    break;
  }
  case 7:
    put(static_cast<float>(power(a.as_float(), b.as_float())));
    break;
  case 8: {
    const float sum = a.as_float() * a.as_float() + b.as_float() * b.as_float();
    put(std::sqrt(sum));
    break;
  }
  case 9:
    put(angle_out(arctangent2(a.as_float(), b.as_float())));
    break;
  case 16:
    a.is_float ? put(-a.as_float()) : put(wrap(0 - ua));
    break;
  case 17:
    if (floats) {
      put(to_int(std::floor(a.as_float())));
    }
    break;
  case 18:
    if (!(a.as_float() >= 0)) {
      return 1;
    }
    put(std::sqrt(a.as_float()));
    break;
  case 19:
    put(static_cast<float>(sine(angle_in(a.as_float()))));
    break;
  case 20:
    put(static_cast<float>(cosine(angle_in(a.as_float()))));
    break;
  case 21: {
    const double angle = angle_in(a.as_float());
    put(static_cast<float>(sine(angle) / cosine(angle)));
    break;
  }
  case 22:
    put(angle_out(arctangent(a.as_float())));
    break;
  case 23:
    put(static_cast<float>(exponential(a.as_float())));
    break;
  case 24:
    if (!(a.as_float() >= 0)) {
      return 1;
    }
    put(static_cast<float>(logarithm(a.as_float())));
    break;
  case 25:
    if (a.is_float) {
      put(std::abs(a.as_float()));
    } else if (a.as_int() < 0) {
      put(wrap(0 - ua));
    }
    break;
  case 26: {
    const float value = a.as_float();
    const int sign = a.is_float ? (value < 0 ? -1 : value != 0 ? 1 : 0) : (a.as_int() > 0) - (a.as_int() < 0);
    put(static_cast<std::int32_t>(sign));
    break;
  }
  case 27:
    put(static_cast<float>(random() % 32000 / 32000.0));
    break;
  case 28:
    if (ua > 0) {
      put(wrap(random() % ua));
    }
    break;
  case 32:
    add_decimals(memory_.word(parameters + 4));
    break;
  case 33:
    return from_text(memory_.word(parameters + 4));
  case 34:
    to_text(memory_.word(parameters + 4));
    break;
  case 35:
    degrees_ = memory_.read(parameters) != 0;
    break;
  default:
    break;
  }
  return 0;
}

// Decimal places as two digits a byte, up to a digit of 15.
void Maths::add_decimals(int from) {
  constexpr int kEnd = 15;
  std::uint32_t digits = 0;
  std::uint32_t scale = 1;
  for (int i = 0, digit = 0; digit != kEnd && i < 0x10000; ++i) {
    for (const int shift : {4, 0}) {
      digit = memory_.read(from + i) >> shift & 0x0F;
      if (digit != kEnd) {
        digits = digits * 10 + static_cast<std::uint32_t>(digit);
        scale *= 10;
      }
    }
  }
  put(read(first_).as_float() + static_cast<float>(digits) / static_cast<float>(scale));
}

std::uint8_t Maths::from_text(int from) {
  std::array<char, 32> text{};
  const std::size_t length = memory_.read(from);
  if (length >= text.size()) {
    return 1;
  }
  for (std::size_t i = 0; i < length; ++i) {
    text[i] = static_cast<char>(memory_.read(from + 1 + static_cast<int>(i)));
  }
  char* end = nullptr;
  const auto value = static_cast<float>(std::strtod(text.data(), &end));
  if (end == text.data() || *end != '\0') {
    return 1;
  }
  if (value != std::floor(value)) {
    put(value);
  } else {
    put(to_int(value));
  }
  return 0;
}

void Maths::to_text(int to) {
  const Number number = read(first_);
  NumberText text;
  if (number.is_float) {
    text = print_float(number.as_float());
  } else {
    const std::int64_t value = number.as_int();
    append(text, value < 0 ? "-" : "");
    append_digits(text, static_cast<std::uint32_t>(std::abs(value)), 1);
  }
  int at = to;
  memory_.write(at++, static_cast<std::uint8_t>(text.length));
  for (const char letter : text.view()) {
    memory_.write(at++, static_cast<std::uint8_t>(letter));
  }
  memory_.write(at, 0);
}

} // namespace vitrine::neo6502
