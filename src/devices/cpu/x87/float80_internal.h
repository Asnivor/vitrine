// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/x87/float80.h"
#include "devices/cpu/x87/uint128.h"

namespace vitrine::devices::x87 {

// A number while it is worked on: significand / 2^127 * 2^exponent. normalize() brings its leading 1 to bit 127. The
// lowest bit may stand for everything below it (a sticky bit), so rounding sees whether there was more.
struct Wide {
  bool negative = false;
  int exponent = 0;
  UInt128 significand;

  [[nodiscard]] bool is_zero() const { return significand.is_zero(); }
  void normalize() {
    if (!significand.is_zero()) {
      const int shift = significand.leading_zeros();
      significand = shift_left(significand, shift);
      exponent -= shift;
    }
  }
};

// The value of a finite number, normalized.
Wide widen(Float80 a);
// Rounds to the context's precision and the 80-bit number's range, with the overflow, underflow and precision
// exceptions. `wide` must be normalized and not zero.
Float80 round(const Wide& wide, FloatContext& context);
// Deals with operands that aren't numbers: true if `result` is already the answer.
bool special_operands(Float80 a, Float80 b, Float80& result, FloatContext& context);
bool special_operand(Float80 a, Float80& result, FloatContext& context);
// Notes denormal operands, which come after invalid ones and divisions by zero. True if that exception isn't masked:
// then the operation isn't carried out.
bool stopped_by_denormal(Float80 a, Float80 b, FloatContext& context);
Float80 invalid(FloatContext& context);

} // namespace vitrine::devices::x87
