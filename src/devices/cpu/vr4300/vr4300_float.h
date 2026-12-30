// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ e4500a5579214f1236e09016e2267b181cdbb859 ares/n64/cpu/interpreter-fpu.cpp
// (ISC, licenses/ares-ISC.txt)

#pragma once

#include <cstdint>

namespace vitrine::devices::vr4300 {

// What an operation raises, in the order that the control register has the bits.
inline constexpr std::uint32_t kInexact = 0x01, kUnderflow = 0x02, kOverflow = 0x04, kDivideByZero = 0x08,
                               kInvalid = 0x10, kUnimplemented = 0x20;

// The control register, FCR31.
inline constexpr std::uint32_t kRoundBits = 0x03, kFlagShift = 2, kEnableShift = 7, kCauseShift = 12,
                               kCauseBits = 0x3F000, kCondition = 0x800000, kFlush = 0x1000000,
                               kControlBits = 0x0183FFFF;

enum class Arithmetic : std::uint8_t { kAdd, kSubtract, kMultiply, kDivide, kSquareRoot, kAbsolute, kNegate };
enum class Rounding : std::uint8_t { kNearest, kZero, kUp, kDown }; // as the control register has them

// A number's bits, singles and words in the lower half. With kUnimplemented raised there is no result.
struct FloatResult {
  std::uint64_t bits;
  std::uint32_t raised;
};

// `control` is FCR31: its rounding, and whether a result that is too small may become zero.
// `by_host` always asks the host's own flags, to test the quicker way against.
// The same everywhere: what the host's processors do differently (which NaN, and when a result is tiny) is done here.
template <class Bits> // std::uint32_t, a single, or std::uint64_t, a double
[[nodiscard]] FloatResult arithmetic(Arithmetic operation, Bits a, Bits b, std::uint32_t control, bool by_host = false);
[[nodiscard]] FloatResult double_to_single(std::uint64_t bits, std::uint32_t control);
[[nodiscard]] FloatResult single_to_double(std::uint32_t bits);
template <class Bits>
[[nodiscard]] FloatResult to_integer(Bits bits, Rounding rounding, bool is_long);
template <class Bits>
[[nodiscard]] FloatResult from_integer(std::int64_t value, std::uint32_t control);

// C.cond.fmt: `condition` is the instruction's lowest four bits. The result is 0 or 1.
template <class Bits>
[[nodiscard]] FloatResult compare(Bits a, Bits b, unsigned condition);

} // namespace vitrine::devices::vr4300
