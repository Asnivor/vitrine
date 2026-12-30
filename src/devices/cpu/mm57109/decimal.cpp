// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/mm57109/decimal.h"

#include <array>
#include <cstddef>
#include <utility>

namespace vitrine::devices::mm57109 {
namespace {

constexpr std::array<std::uint64_t, 20> kPowers = [] {
  std::array<std::uint64_t, 20> powers{};
  std::uint64_t power = 1;
  for (auto& entry : powers) {
    entry = power;
    power *= 10;
  }
  return powers;
}();
constexpr std::uint64_t kLimit = kPowers[Decimal::kDigits];      // one more than the largest mantissa
constexpr std::uint64_t kLeast = kPowers[Decimal::kDigits - 1];  // the smallest
constexpr std::uint64_t kHalf = kPowers[Decimal::kDigits / 2];

constexpr Decimal kOne{false, 0, kLeast};
constexpr Decimal kOneHalf{false, -1, 5 * kLeast};
constexpr Decimal kLn2{false, -1, 693147180559945309};
constexpr Decimal kDegree{false, -2, 174532925199432958}; // a degree in radians

Decimal normalised(bool negative, int exponent, std::uint64_t mantissa) {
  if (mantissa == 0) {
    return {};
  }
  while (mantissa >= kLimit) {
    mantissa /= 10;
    ++exponent;
  }
  while (mantissa < kLeast) {
    mantissa *= 10;
    --exponent;
  }
  return {negative, exponent, mantissa};
}

// The sum of a power series: `next` makes each term of the one before it, until they no longer count.
template <class Next>
Decimal series(Decimal sum, Decimal term, Next next) {
  for (int n = 1; !term.zero() && term.exponent > sum.exponent - Decimal::kDigits; ++n) {
    term = next(term, n);
    sum = sum + term;
  }
  return sum;
}

// Of 0 to 45 degrees.
Decimal small_sine(const Decimal& degrees) {
  const Decimal x = degrees * kDegree;
  const Decimal square = -(x * x);
  return series(x, x, [&](const Decimal& term, int n) {
    return term * square / Decimal::of(static_cast<std::uint64_t>(2 * n) * static_cast<std::uint64_t>(2 * n + 1));
  });
}
Decimal small_cosine(const Decimal& degrees) {
  const Decimal x = degrees * kDegree;
  const Decimal square = -(x * x);
  return series(kOne, kOne, [&](const Decimal& term, int n) {
    return term * square / Decimal::of(static_cast<std::uint64_t>(2 * n - 1) * static_cast<std::uint64_t>(2 * n));
  });
}

// The sine of `quarters` right angles more than x degrees.
Decimal sine_from(const Decimal& x, int quarters) {
  const Decimal right_angle = Decimal::of(90);
  Decimal angle = x.magnitude();
  int quarter = static_cast<int>((angle / right_angle).whole().to_int());
  angle = angle - Decimal::of(static_cast<std::uint64_t>(quarter)) * right_angle;
  if (x.negative && !angle.zero()) {
    angle = right_angle - angle;
    quarter = -quarter - 1;
  } else if (x.negative) {
    quarter = -quarter;
  }
  quarter = (quarter + quarters) & 3;
  if ((quarter & 1) != 0) {
    angle = right_angle - angle;
  }
  const Decimal eighth = Decimal::of(45);
  const Decimal result = angle <= eighth ? small_sine(angle) : small_cosine(right_angle - angle);
  return quarter >= 2 ? -result : result;
}

} // namespace

Decimal Decimal::of(std::uint64_t value, int power) { return normalised(false, power + kDigits - 1, value); }

Decimal Decimal::rounded(int digits) const {
  if (digits >= kDigits) {
    return *this;
  }
  const std::uint64_t unit = kPowers[static_cast<std::size_t>(kDigits - digits)];
  return normalised(negative, exponent, (mantissa + unit / 2) / unit * unit);
}

Decimal Decimal::whole() const {
  if (exponent < 0) {
    return {};
  }
  if (exponent >= kDigits - 1) {
    return *this;
  }
  const std::uint64_t unit = kPowers[static_cast<std::size_t>(kDigits - 1 - exponent)];
  return normalised(negative, exponent, mantissa / unit * unit);
}

std::int64_t Decimal::to_int() const {
  if (exponent < 0) {
    return 0;
  }
  const auto value = static_cast<std::int64_t>(mantissa / kPowers[static_cast<std::size_t>(kDigits - 1 - exponent)]);
  return negative ? -value : value;
}

Decimal operator+(const Decimal& a, const Decimal& b) {
  if (a.zero() || b.zero()) {
    return a.zero() ? b : a;
  }
  const bool swap = b.exponent > a.exponent || (b.exponent == a.exponent && b.mantissa > a.mantissa);
  const Decimal& large = swap ? b : a;
  const Decimal& small = swap ? a : b;
  const int shift = large.exponent - small.exponent;
  const std::uint64_t other = shift < Decimal::kDigits ? small.mantissa / kPowers[static_cast<std::size_t>(shift)] : 0;
  return normalised(large.negative, large.exponent,
                    large.negative == small.negative ? large.mantissa + other : large.mantissa - other);
}

Decimal operator-(const Decimal& a, const Decimal& b) { return a + -b; }

Decimal operator*(const Decimal& a, const Decimal& b) {
  if (a.zero() || b.zero()) {
    return {};
  }
  const std::uint64_t a1 = a.mantissa / kHalf;
  const std::uint64_t a0 = a.mantissa % kHalf;
  const std::uint64_t b1 = b.mantissa / kHalf;
  const std::uint64_t b0 = b.mantissa % kHalf;
  // The top eighteen or nineteen digits of the product: ten times the high half keeps one more when it is short.
  const std::uint64_t middle = a1 * b0 + a0 * b1 + a0 * b0 / kHalf;
  const std::uint64_t high = a1 * b1 + middle / kHalf;
  if (high >= kLeast) {
    return {a.negative != b.negative, a.exponent + b.exponent + 1, high};
  }
  return {a.negative != b.negative, a.exponent + b.exponent, high * 10 + middle % kHalf / (kHalf / 10)};
}

Decimal operator/(const Decimal& a, const Decimal& b) {
  if (a.zero()) {
    return {};
  }
  std::uint64_t rest = a.mantissa;
  std::uint64_t quotient = 0;
  int exponent = a.exponent - b.exponent;
  if (rest < b.mantissa) {
    rest *= 10;
    --exponent;
  }
  for (int digit = 0; digit < Decimal::kDigits; ++digit) {
    quotient = quotient * 10 + rest / b.mantissa;
    rest = rest % b.mantissa * 10;
  }
  return {a.negative != b.negative, exponent, quotient};
}

std::strong_ordering operator<=>(const Decimal& a, const Decimal& b) {
  const Decimal difference = a - b;
  return difference.zero()      ? std::strong_ordering::equal
         : difference.negative ? std::strong_ordering::less
                               : std::strong_ordering::greater;
}

Decimal square_root(const Decimal& x) {
  if (x.zero()) {
    return {};
  }
  // Newton's method, from a number that is right to within ten times
  Decimal root{false, x.exponent >= 0 ? x.exponent / 2 : -((1 - x.exponent) / 2), 2 * kLeast};
  constexpr int kSteps = 10;
  for (int step = 0; step < kSteps; ++step) {
    root = (root + x / root) * kOneHalf;
  }
  return root;
}

Decimal natural_log(const Decimal& x) {
  Decimal rest{false, 0, x.mantissa};
  Decimal result = x.exponent < 0 ? -(Decimal::of(static_cast<std::uint64_t>(-x.exponent)) * kLn10)
                                  : Decimal::of(static_cast<std::uint64_t>(x.exponent)) * kLn10;
  while (rest.mantissa >= 2 * kLeast) {
    rest = rest * kOneHalf;
    result = result + kLn2;
  }
  // ln x = 2 artanh((x - 1) / (x + 1))
  const Decimal ratio = (rest - kOne) / (rest + kOne);
  const Decimal square = ratio * ratio;
  Decimal power = ratio;
  Decimal sum = ratio;
  for (std::uint64_t n = 3; !power.zero() && power.exponent > sum.exponent - Decimal::kDigits; n += 2) {
    power = power * square;
    sum = sum + power / Decimal::of(n);
  }
  return result + sum + sum;
}

Decimal power_of_ten(const Decimal& x) {
  Decimal whole = x.whole();
  Decimal rest = x - whole;
  if (rest.negative) {
    rest = rest + kOne;
    whole = whole - kOne;
  }
  const Decimal argument = rest * kLn10;
  Decimal result = series(kOne, kOne, [&](const Decimal& term, int n) {
    return term * argument / Decimal::of(static_cast<std::uint64_t>(n));
  });
  result.exponent += static_cast<int>(whole.to_int());
  return result;
}

Decimal sine_of_degrees(const Decimal& x) { return sine_from(x, 0); }
Decimal cosine_of_degrees(const Decimal& x) { return sine_from(x, 1); }

Decimal arctangent_in_degrees(const Decimal& x) {
  Decimal argument = x.magnitude();
  const bool inverse = argument > kOne;
  if (inverse) {
    argument = kOne / argument;
  }
  const bool turned = argument > Decimal{false, -1, 4 * kLeast};
  if (turned) { // atan a = 45 degrees - atan((1 - a) / (1 + a))
    argument = (kOne - argument) / (kOne + argument);
  }
  const Decimal square = -(argument * argument);
  Decimal power = argument;
  Decimal sum = argument;
  for (std::uint64_t n = 3; !power.zero() && power.exponent > sum.exponent - Decimal::kDigits; n += 2) {
    power = power * square;
    sum = sum + power / Decimal::of(n);
  }
  Decimal angle = sum / kDegree;
  if (turned) {
    angle = Decimal::of(45) - angle;
  }
  if (inverse) {
    angle = Decimal::of(90) - angle;
  }
  return x.negative ? -angle : angle;
}

} // namespace vitrine::devices::mm57109
