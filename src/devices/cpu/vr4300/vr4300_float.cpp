// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ e4500a5579214f1236e09016e2267b181cdbb859 ares/n64/cpu/interpreter-fpu.cpp
// (ISC, licenses/ares-ISC.txt)

#include "devices/cpu/vr4300/vr4300_float.h"

#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <type_traits>

#if defined(_M_X64) || defined(__x86_64__)
#define VITRINE_VR4300_SSE 1
#include <immintrin.h>
#else
#include <cfenv>
#endif

namespace vitrine::devices::vr4300 {
namespace {

template <class Bits>
struct Format;
template <>
struct Format<std::uint32_t> {
  using Float = float;
  static constexpr std::uint32_t kSign = 0x80000000u, kInfinity = 0x7F800000u, kSmallest = 0x00800000u,
                                 kSignals = 0x00400000u, kNan = 0x7FBFFFFFu;
  static constexpr float kScale = 0x1p+64f;
};
template <>
struct Format<std::uint64_t> {
  using Float = double;
  static constexpr std::uint64_t kSign = 0x8000000000000000u, kInfinity = 0x7FF0000000000000u,
                                 kSmallest = 0x0010000000000000u, kSignals = 0x0008000000000000u,
                                 kNan = 0x7FF7FFFFFFFFFFFFu;
  static constexpr double kScale = 0x1p+128;
};

template <class Bits>
constexpr Bits magnitude(Bits bits) {
  return bits & static_cast<Bits>(~Format<Bits>::kSign);
}
template <class Bits>
constexpr bool is_nan(Bits bits) {
  return magnitude(bits) > Format<Bits>::kInfinity;
}
// MIPS had its NaNs before the standard: the bit that makes one quiet elsewhere makes it signal here.
template <class Bits>
constexpr bool is_signalling(Bits bits) {
  return is_nan(bits) && (bits & Format<Bits>::kSignals) != 0;
}
template <class Bits>
constexpr bool is_subnormal(Bits bits) {
  return magnitude(bits) != 0 && magnitude(bits) < Format<Bits>::kSmallest;
}

// The host's rounding and what it raises, for as long as this lives.
class Host {
public:
  explicit Host(std::uint32_t control) {
#ifdef VITRINE_VR4300_SSE
    static constexpr std::array<unsigned, 4> kModes{0x0000, 0x6000, 0x4000, 0x2000};
    before_ = _mm_getcsr();
    _mm_setcsr(0x1F80u | kModes[control & kRoundBits]);
#else
    static constexpr std::array<int, 4> kModes{FE_TONEAREST, FE_TOWARDZERO, FE_UPWARD, FE_DOWNWARD};
    before_ = std::fegetround();
    std::fesetround(kModes[control & kRoundBits]);
    std::feclearexcept(FE_ALL_EXCEPT);
#endif
  }
  ~Host() {
#ifdef VITRINE_VR4300_SSE
    _mm_setcsr(before_);
#else
    std::fesetround(before_);
#endif
  }
  Host(const Host&) = delete;
  Host& operator=(const Host&) = delete;

  // Without the underflow.
  [[nodiscard]] std::uint32_t raised() const {
#ifdef VITRINE_VR4300_SSE
    const unsigned host = _mm_getcsr();
    return ((host & 0x20u) != 0 ? kInexact : 0) | ((host & 0x08u) != 0 ? kOverflow : 0) |
           ((host & 0x04u) != 0 ? kDivideByZero : 0) | ((host & 0x01u) != 0 ? kInvalid : 0);
#else
    const int host = std::fetestexcept(FE_ALL_EXCEPT);
    return ((host & FE_INEXACT) != 0 ? kInexact : 0) | ((host & FE_OVERFLOW) != 0 ? kOverflow : 0) |
           ((host & FE_DIVBYZERO) != 0 ? kDivideByZero : 0) | ((host & FE_INVALID) != 0 ? kInvalid : 0);
#endif
  }

private:
#ifdef VITRINE_VR4300_SSE
  unsigned before_;
#else
  int before_;
#endif
};

template <class Float>
Float work_out(Arithmetic operation, Float left, Float right) {
  // Volatile, so that the compiler leaves the work between the two looks at the host's flags.
  const volatile Float a = left;
  const volatile Float b = right;
  volatile Float result = 0;
  switch (operation) {
  case Arithmetic::kAdd:
    result = a + b;
    break;
  case Arithmetic::kSubtract:
    result = a - b;
    break;
  case Arithmetic::kMultiply:
    result = a * b;
    break;
  case Arithmetic::kDivide:
    result = a / b;
    break;
  default:
    result = std::sqrt(static_cast<Float>(a));
    break;
  }
  return result;
}

// What a result becomes on its way to the register: `tiny` where it was below the smallest normal number before it was
// rounded to one.
template <class Bits>
FloatResult finish(Bits bits, std::uint32_t raised, bool tiny, std::uint32_t control) {
  using F = Format<Bits>;
  if (is_nan(bits)) {
    return {F::kNan, raised};
  }
  tiny = tiny || is_subnormal(bits) || (magnitude(bits) == 0 && (raised & kInexact) != 0);
  if (!tiny) {
    return {bits, raised};
  }
  if ((control & kFlush) == 0 || (control >> kEnableShift & (kInexact | kUnderflow)) != 0) {
    return {0, kUnimplemented};
  }
  raised |= kInexact | kUnderflow;
  if (is_subnormal(bits)) {
    const Bits sign = bits & F::kSign;
    const auto rounding = static_cast<Rounding>(control & kRoundBits);
    const bool away = sign == 0 ? rounding == Rounding::kUp : rounding == Rounding::kDown;
    bits = sign | (away ? F::kSmallest : Bits{0});
  }
  return {bits, raised};
}

// What an operand raises before anything is worked out.
template <class Bits>
std::uint32_t operand(Bits bits) {
  if (is_subnormal(bits) || (is_nan(bits) && !is_signalling(bits))) {
    return kUnimplemented;
  }
  return is_nan(bits) ? kInvalid : 0;
}

// The value has to be below 2^53, so its whole part and what is left over are exact.
template <class Float>
std::int64_t whole(Float value, Rounding rounding) {
  const auto part = static_cast<std::int64_t>(value);
  const Float rest = value - static_cast<Float>(part);
  switch (rounding) {
  case Rounding::kZero:
    return part;
  case Rounding::kUp:
    return part + (rest > 0 ? 1 : 0);
  case Rounding::kDown:
    return part - (rest < 0 ? 1 : 0);
  case Rounding::kNearest:
    break;
  }
  const Float size = std::fabs(rest);
  if (size > Float{0.5} || (size == Float{0.5} && (part & 1) != 0)) {
    return part + (rest < 0 ? -1 : 1);
  }
  return part;
}

// ---- without the host's flags ----
// Setting and reading those takes longer than the work itself. When the control register asks for the nearest number,
// as the host has it anyway, and no number is near the ends of its range, what was lost can be worked out exactly.

template <class Bits>
struct Range;
template <>
struct Range<std::uint32_t> { // all but the lowest exponent of normal numbers, whose results may have been rounded up
  static constexpr std::uint32_t kLow = 0x01000000u, kHigh = 0x7F800000u;
};
template <>
struct Range<std::uint64_t> { // so far from the ends that no part of a product can leave them
  static constexpr std::uint64_t kLow = 0x2000000000000000u, kHigh = 0x5FF0000000000000u;
};
template <class Bits>
constexpr bool in_range(Bits bits) {
  return magnitude(bits) - Range<Bits>::kLow < Range<Bits>::kHigh - Range<Bits>::kLow;
}

// The part of a + b that `sum` doesn't have (Knuth).
double lost_in_sum(double a, double b, double sum) {
  const double back = sum - a;
  return (a - (sum - back)) + (b - back);
}
// The part of a * b that `product` doesn't have (Dekker).
double lost_in_product(double a, double b, double product) {
  constexpr double kSplit = 0x1p+27 + 1;
  const double wide_a = a * kSplit;
  const double wide_b = b * kSplit;
  const double high_a = wide_a - (wide_a - a);
  const double high_b = wide_b - (wide_b - b);
  const double low_a = a - high_a;
  const double low_b = b - high_b;
  return ((high_a * high_b - product) + high_a * low_b + low_a * high_b) + low_a * low_b;
}

// Whether that could be done; both operands are in range or zero.
bool quick(Arithmetic operation, std::uint32_t left, std::uint32_t right, FloatResult& result) {
  const double a = std::bit_cast<float>(left);
  const double b = std::bit_cast<float>(right);
  double exact = 0;
  bool lost = false;
  float rounded = 0;
  // Twice the digits and two more: rounding first to a double and then to a single gives the nearest single.
  switch (operation) {
  case Arithmetic::kAdd:
    exact = a + b;
    lost = lost_in_sum(a, b, exact) != 0;
    rounded = static_cast<float>(exact);
    break;
  case Arithmetic::kSubtract:
    exact = a - b;
    lost = lost_in_sum(a, -b, exact) != 0;
    rounded = static_cast<float>(exact);
    break;
  case Arithmetic::kMultiply:
    exact = a * b;
    rounded = static_cast<float>(exact);
    break;
  case Arithmetic::kDivide:
    if (b == 0) {
      return false;
    }
    exact = a / b;
    rounded = static_cast<float>(exact);
    lost = double{rounded} * b != a;
    break;
  default:
    if (a < 0) {
      return false;
    }
    exact = std::sqrt(a);
    rounded = static_cast<float>(exact);
    lost = double{rounded} * double{rounded} != a;
    break;
  }
  const auto bits = std::bit_cast<std::uint32_t>(rounded);
  if (!in_range(bits) && exact != 0) {
    return false;
  }
  result = {bits, lost || double{rounded} != exact ? kInexact : 0};
  return true;
}

bool quick(Arithmetic operation, std::uint64_t left, std::uint64_t right, FloatResult& result) {
  const double a = std::bit_cast<double>(left);
  const double b = std::bit_cast<double>(right);
  double rounded = 0;
  double lost = 0;
  switch (operation) {
  case Arithmetic::kAdd:
    rounded = a + b;
    lost = lost_in_sum(a, b, rounded);
    break;
  case Arithmetic::kSubtract:
    rounded = a - b;
    lost = lost_in_sum(a, -b, rounded);
    break;
  case Arithmetic::kMultiply:
    rounded = a * b;
    lost = lost_in_product(a, b, rounded);
    break;
  case Arithmetic::kDivide: {
    if (b == 0) {
      return false;
    }
    rounded = a / b;
    const double back = rounded * b;
    lost = (a - back) - lost_in_product(rounded, b, back);
    break;
  }
  default: {
    if (a < 0) {
      return false;
    }
    rounded = std::sqrt(a);
    const double back = rounded * rounded;
    lost = (a - back) - lost_in_product(rounded, rounded, back);
    break;
  }
  }
  const auto bits = std::bit_cast<std::uint64_t>(rounded);
  if (!in_range(bits) && (rounded != 0 || (a != 0 && b != 0 && operation >= Arithmetic::kMultiply))) {
    return false;
  }
  result = {bits, lost != 0 ? kInexact : 0};
  return true;
}

} // namespace

template <class Bits>
FloatResult arithmetic(Arithmetic operation, Bits a, Bits b, std::uint32_t control, bool by_host) {
  using F = Format<Bits>;
  using Float = typename F::Float;
  const bool two = operation <= Arithmetic::kDivide;
  if (!by_host && (control & kRoundBits) == 0 && operation <= Arithmetic::kSquareRoot &&
      (in_range(a) || magnitude(a) == 0) && (!two || in_range(b) || magnitude(b) == 0)) {
    FloatResult result{};
    if (quick(operation, a, b, result)) {
      return result;
    }
  }
  std::uint32_t raised = operand(a) | (two ? operand(b) : 0);
  if ((raised & kUnimplemented) != 0) {
    return {0, kUnimplemented};
  }
  if (raised != 0) {
    return {F::kNan, raised};
  }
  if (operation == Arithmetic::kAbsolute) {
    return {magnitude(a), 0};
  }
  if (operation == Arithmetic::kNegate) {
    return {static_cast<Bits>(a ^ F::kSign), 0};
  }
  const Float left = std::bit_cast<Float>(a);
  const Float right = std::bit_cast<Float>(b);
  const Host host(control);
  const Bits result = std::bit_cast<Bits>(work_out(operation, left, right));
  raised = host.raised();
  bool tiny = false;
  if (magnitude(result) == F::kSmallest && (raised & kInexact) != 0) {
    // Rounded to the smallest normal number, from below or from above? The same work on larger numbers tells.
    const Float larger = work_out(operation, left * F::kScale, right);
    tiny = std::fabs(larger) < std::bit_cast<Float>(F::kSmallest) * F::kScale;
  }
  return finish(result, raised, tiny, control);
}
template FloatResult arithmetic(Arithmetic, std::uint32_t, std::uint32_t, std::uint32_t, bool);
template FloatResult arithmetic(Arithmetic, std::uint64_t, std::uint64_t, std::uint32_t, bool);

FloatResult double_to_single(std::uint64_t bits, std::uint32_t control) {
  using F = Format<std::uint32_t>;
  std::uint32_t raised = operand(bits);
  if (raised != 0) {
    return {F::kNan, raised};
  }
  if ((control & kRoundBits) == 0) {
    const auto value = std::bit_cast<double>(bits);
    const auto single = static_cast<float>(value);
    if (in_range(std::bit_cast<std::uint32_t>(single)) || value == 0) {
      return {std::bit_cast<std::uint32_t>(single), double{single} != value ? kInexact : 0};
    }
  }
  const Host host(control);
  const auto convert = [](double from) {
    const volatile double value = from;
    const volatile float result = static_cast<float>(value);
    return static_cast<float>(result);
  };
  const auto result = std::bit_cast<std::uint32_t>(convert(std::bit_cast<double>(bits)));
  raised = host.raised();
  bool tiny = false;
  if (magnitude(result) == F::kSmallest && (raised & kInexact) != 0) {
    tiny = std::fabs(convert(std::bit_cast<double>(bits) * double{F::kScale})) <
           std::bit_cast<float>(F::kSmallest) * F::kScale;
  }
  return finish(result, raised, tiny, control);
}

FloatResult single_to_double(std::uint32_t bits) {
  const std::uint32_t raised = operand(bits);
  if (raised != 0) {
    return {Format<std::uint64_t>::kNan, raised};
  }
  return {std::bit_cast<std::uint64_t>(static_cast<double>(std::bit_cast<float>(bits))), 0};
}

template <class Bits>
FloatResult to_integer(Bits bits, Rounding rounding, bool is_long) {
  using Float = typename Format<Bits>::Float;
  if (is_subnormal(bits) || magnitude(bits) >= Format<Bits>::kInfinity) {
    return {0, kUnimplemented};
  }
  const Float value = std::bit_cast<Float>(bits);
  if (is_long ? std::fabs(value) >= Float{0x1p+53} : value >= Float{0x1p+31} || value < -Float{0x1p+31}) {
    return {0, kUnimplemented};
  }
  const std::int64_t integer = whole(value, rounding);
  if (!is_long && integer >= std::int64_t{1} << 31) {
    return {0, kUnimplemented};
  }
  return {is_long ? static_cast<std::uint64_t>(integer) : static_cast<std::uint32_t>(integer),
          static_cast<Float>(integer) != value ? kInexact : 0};
}
template FloatResult to_integer(std::uint32_t, Rounding, bool);
template FloatResult to_integer(std::uint64_t, Rounding, bool);

template <class Bits>
FloatResult from_integer(std::int64_t value, std::uint32_t control) {
  using Float = typename Format<Bits>::Float;
  constexpr std::int64_t kLimit = std::int64_t{1} << 55;
  if (value >= kLimit || value < -kLimit) {
    return {0, kUnimplemented};
  }
  constexpr std::int64_t kExact = std::int64_t{1} << 53;
  if ((control & kRoundBits) == 0 && value <= kExact && value >= -kExact) {
    const auto exact = static_cast<double>(value);
    const auto result = static_cast<Float>(exact);
    return {std::bit_cast<Bits>(result), double{result} != exact ? kInexact : 0};
  }
  const Host host(control);
  const volatile std::int64_t from = value;
  const volatile Float result = static_cast<Float>(from);
  return {std::bit_cast<Bits>(static_cast<Float>(result)), host.raised()};
}
template FloatResult from_integer<std::uint32_t>(std::int64_t, std::uint32_t);
template FloatResult from_integer<std::uint64_t>(std::int64_t, std::uint32_t);

template <class Bits>
FloatResult compare(Bits a, Bits b, unsigned condition) {
  using Float = typename Format<Bits>::Float;
  if (is_nan(a) || is_nan(b)) {
    const bool invalid = (condition & 8) != 0 || is_signalling(a) || is_signalling(b);
    return {condition & 1u, invalid ? kInvalid : 0};
  }
  const Float left = std::bit_cast<Float>(a);
  const Float right = std::bit_cast<Float>(b);
  return {((condition & 2) != 0 && left == right) || ((condition & 4) != 0 && left < right) ? 1u : 0u, 0};
}
template FloatResult compare(std::uint32_t, std::uint32_t, unsigned);
template FloatResult compare(std::uint64_t, std::uint64_t, unsigned);

} // namespace vitrine::devices::vr4300
