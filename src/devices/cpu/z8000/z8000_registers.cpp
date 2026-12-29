// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/devices/cpu/z8000/z8000.cpp and z8000ops.hxx (BSD-3-Clause, copyright-holders Juergen
//               Buchmueller, Ernesto Corvi)

#include "devices/cpu/z8000/z8000_registers.h"

#include <algorithm>
#include <bit>
#include <limits>
#include <span>
#include <utility>

namespace vitrine::devices {

namespace {

template <class Value>
constexpr Value kTopBit = static_cast<Value>(Value{1} << (std::numeric_limits<Value>::digits - 1));

template <class Value>
bool negative(Value value) {
  return (value & kTopBit<Value>) != 0;
}

} // namespace

void Z8000Registers::clear_registers() {
  registers_.fill(0);
  fcw_ = 0;
  other_stack_segment_ = 0;
  other_stack_offset_ = 0;
}

void Z8000Registers::sync_registers(emu::StateArchive& archive) {
  archive.sync_array("registers", std::span(registers_));
  archive.sync("fcw", fcw_);
  archive.sync("other_stack_segment", other_stack_segment_);
  archive.sync("other_stack_offset", other_stack_offset_);
}

void Z8000Registers::set_fcw(std::uint16_t new_value) {
  constexpr std::uint16_t kImplemented = 0xF8FC; // the reserved bits read as zeros (measured)
  const auto value = static_cast<std::uint16_t>(new_value & kImplemented);
  const auto changed = static_cast<std::uint16_t>(value ^ fcw_);
  if ((changed & kSystem) != 0) {
    std::swap(registers_[15], other_stack_offset_);
  }
  // The system's R14 is only in use in segmented system mode; normal mode and non-segmented system mode share the
  // other one.
  const bool was_system_stack = (fcw_ & (kSystem | kSegmented)) == (kSystem | kSegmented);
  const bool to_system = (value & kSystem) != 0;
  if (to_system ? (changed & (kSystem | kSegmented)) != 0 : was_system_stack) {
    std::swap(registers_[14], other_stack_segment_);
  }
  fcw_ = value;
}

bool Z8000Registers::condition(unsigned code) const {
  const bool less = flag(kParityOverflow) != flag(kSign);
  bool met = false;
  switch (code & 7) {
  case 0: met = false; break;
  case 1: met = less; break;
  case 2: met = flag(kZero) || less; break;
  case 3: met = flag(kZero) || flag(kCarry); break;
  case 4: met = flag(kParityOverflow); break;
  case 5: met = flag(kSign); break;
  case 6: met = flag(kZero); break;
  default: met = flag(kCarry); break;
  }
  return (code & 8) != 0 ? !met : met;
}

template <class Value>
void Z8000Registers::set_zero_and_sign(Value result) {
  set_flag(kZero, result == 0);
  set_flag(kSign, negative(result));
}

template <class Value>
Value Z8000Registers::add(Value left, Value right, bool carry) {
  const std::uint64_t sum = std::uint64_t{left} + right + (carry ? 1U : 0U);
  const auto result = static_cast<Value>(sum);
  set_zero_and_sign(result);
  set_flag(kCarry, sum > std::numeric_limits<Value>::max());
  set_flag(kParityOverflow, negative(static_cast<Value>((left ^ result) & (right ^ result))));
  if constexpr (sizeof(Value) == 1) {
    set_flag(kDecimalAdjust, false);
    set_flag(kHalfCarry, ((left ^ right ^ result) & 0x10) != 0);
  }
  return result;
}

template <class Value>
Value Z8000Registers::subtract(Value left, Value right, bool borrow) {
  compare(left, right);
  if (borrow) {
    const auto result = static_cast<Value>(left - right - 1);
    set_zero_and_sign(result);
    set_flag(kCarry, left <= right);
    set_flag(kParityOverflow, negative(static_cast<Value>((left ^ right) & (left ^ result))));
  }
  const auto result = static_cast<Value>(left - right - (borrow ? 1 : 0));
  if constexpr (sizeof(Value) == 1) {
    set_flag(kDecimalAdjust, true);
    set_flag(kHalfCarry, ((left ^ right ^ result) & 0x10) != 0);
  }
  return result;
}

template <class Value>
void Z8000Registers::compare(Value left, Value right) {
  const auto result = static_cast<Value>(left - right);
  set_zero_and_sign(result);
  set_flag(kCarry, left < right);
  set_flag(kParityOverflow, negative(static_cast<Value>((left ^ right) & (left ^ result))));
}

template <class Value>
Value Z8000Registers::increment(Value value, unsigned amount) {
  const auto result = static_cast<Value>(value + amount);
  set_zero_and_sign(result);
  set_flag(kParityOverflow, !negative(value) && negative(result));
  return result;
}

template <class Value>
Value Z8000Registers::decrement(Value value, unsigned amount) {
  const auto result = static_cast<Value>(value - amount);
  set_zero_and_sign(result);
  set_flag(kParityOverflow, negative(value) && !negative(result));
  return result;
}

template <class Value>
Value Z8000Registers::negate(Value value) {
  const auto result = static_cast<Value>(0U - value);
  set_zero_and_sign(result);
  set_flag(kCarry, result != 0);
  set_flag(kParityOverflow, result == kTopBit<Value>);
  return result;
}

template <class Value>
Value Z8000Registers::logical(Value result) {
  set_zero_and_sign(result);
  if constexpr (sizeof(Value) == 1) {
    set_flag(kParityOverflow, std::popcount(result) % 2 == 0);
  }
  return result;
}

std::uint8_t Z8000Registers::decimal_adjust(std::uint8_t value) {
  const bool subtracted = flag(kDecimalAdjust);
  const bool high = flag(kCarry) || value > 0x99; // judged before the low digit is put right (measured)
  unsigned result = value;
  if (flag(kHalfCarry) || (result & 0x0F) > 9) {
    result = (subtracted ? result - 0x06 : result + 0x06) & 0xFF;
  }
  if (high) {
    result = (subtracted ? result - 0x60 : result + 0x60) & 0xFF;
  }
  const auto adjusted = static_cast<std::uint8_t>(result);
  set_zero_and_sign(adjusted);
  set_flag(kCarry, high);
  return adjusted;
}

// The chip works a bit at a time, and its overflow flag remembers a change of sign in any of the steps, in the logical
// shifts too. Measured on a Z8001 (github.com/tpaxia/z8000_test).
template <class Value>
Value Z8000Registers::shift(Value value, int count, bool arithmetic) {
  constexpr int kLongest = 64;
  bool carry = count == 0; // undefined; what the chip gives
  bool overflow = false;
  const int steps = std::min(count < 0 ? -count : count, kLongest);
  for (int step = 0; step < steps; ++step) {
    const Value before = value;
    if (count > 0) {
      carry = negative(value);
      value = static_cast<Value>(value << 1);
    } else {
      carry = (value & 1) != 0;
      value = static_cast<Value>(value >> 1);
      if (arithmetic) {
        value = static_cast<Value>(value | (before & kTopBit<Value>));
      }
    }
    overflow = overflow || negative(static_cast<Value>(before ^ value));
  }
  set_zero_and_sign(value);
  set_flag(kCarry, carry);
  set_flag(kParityOverflow, overflow);
  return value;
}

template <class Value>
Value Z8000Registers::rotate(Value value, Rotation rotation, bool twice) {
  bool carry = flag(kCarry);
  bool overflow = false;
  for (int step = 0; step < (twice ? 2 : 1); ++step) {
    const Value before = value;
    const bool left = rotation == Rotation::Left || rotation == Rotation::LeftThroughCarry;
    const bool through = rotation == Rotation::LeftThroughCarry || rotation == Rotation::RightThroughCarry;
    const bool leaving = left ? negative(value) : (value & 1) != 0;
    const bool entering = through ? carry : leaving;
    if (left) {
      value = static_cast<Value>(value << 1 | (entering ? 1 : 0));
    } else {
      value = static_cast<Value>(value >> 1 | (entering ? kTopBit<Value> : Value{0}));
    }
    carry = leaving;
    overflow = overflow || negative(static_cast<Value>(before ^ value));
  }
  set_zero_and_sign(value);
  set_flag(kCarry, carry);
  set_flag(kParityOverflow, overflow);
  return value;
}

std::uint32_t Z8000Registers::multiply(std::uint16_t left, std::uint16_t right) {
  const std::int32_t product =
      std::int32_t{static_cast<std::int16_t>(left)} * std::int32_t{static_cast<std::int16_t>(right)};
  const auto result = static_cast<std::uint32_t>(product);
  set_zero_and_sign(result);
  set_flag(kCarry, product != static_cast<std::int16_t>(product)); // it doesn't fit the low word
  set_flag(kParityOverflow, false);
  return result;
}

std::uint64_t Z8000Registers::multiply(std::uint32_t left, std::uint32_t right) {
  const std::int64_t product =
      std::int64_t{static_cast<std::int32_t>(left)} * std::int64_t{static_cast<std::int32_t>(right)};
  const auto result = static_cast<std::uint64_t>(product);
  set_zero_and_sign(result);
  set_flag(kCarry, product != static_cast<std::int32_t>(product));
  set_flag(kParityOverflow, false);
  return result;
}

std::uint32_t Z8000Registers::divide(std::uint32_t dividend, std::uint16_t divisor) {
  set_flag(kCarry, false);
  set_flag(kSign, false);
  set_flag(kZero, divisor == 0);
  set_flag(kParityOverflow, divisor == 0);
  if (divisor == 0) {
    return dividend;
  }
  const std::int64_t top = static_cast<std::int32_t>(dividend);
  const std::int64_t bottom = static_cast<std::int16_t>(divisor);
  const std::int64_t quotient = top / bottom;
  const std::int64_t remainder = top % bottom;
  const auto low = static_cast<std::uint16_t>(quotient);
  if (quotient >= -0x8000 && quotient <= 0x7FFF) {
    set_zero_and_sign(low);
  } else {
    set_flag(kParityOverflow, true);
    if (quotient >= -0x10000 && quotient <= 0xFFFF) { // one bit too long: S has the bit that doesn't fit
      set_flag(kCarry, true);
      set_flag(kSign, quotient < 0);
    }
  }
  return static_cast<std::uint32_t>(static_cast<std::uint16_t>(remainder)) << 16 | low;
}

std::uint64_t Z8000Registers::divide(std::uint64_t dividend, std::uint32_t divisor) {
  set_flag(kCarry, false);
  set_flag(kSign, false);
  set_flag(kZero, divisor == 0);
  set_flag(kParityOverflow, divisor == 0);
  if (divisor == 0) {
    return dividend;
  }
  // By magnitudes, since the quotient may be 2 to the 63rd.
  const bool dividend_negative = negative(dividend);
  const bool quotient_negative = dividend_negative != negative(divisor);
  const std::uint64_t top = dividend_negative ? 0U - dividend : dividend;
  const std::uint32_t bottom = negative(divisor) ? 0U - divisor : divisor;
  const std::uint64_t magnitude = top / bottom;
  const auto rest = static_cast<std::uint32_t>(top % bottom);
  const auto low = static_cast<std::uint32_t>(quotient_negative ? 0U - magnitude : magnitude);
  const std::uint32_t remainder = dividend_negative ? 0U - rest : rest;
  constexpr std::uint64_t kLongRange = 0x8000'0000;
  if (magnitude < kLongRange || (quotient_negative && magnitude == kLongRange)) {
    set_zero_and_sign(low);
  } else {
    set_flag(kParityOverflow, true);
    if (magnitude < 2 * kLongRange || (quotient_negative && magnitude == 2 * kLongRange)) {
      set_flag(kCarry, true);
      set_flag(kSign, quotient_negative);
    }
  }
  return static_cast<std::uint64_t>(remainder) << 32 | low;
}

template std::uint8_t Z8000Registers::add(std::uint8_t, std::uint8_t, bool);
template std::uint16_t Z8000Registers::add(std::uint16_t, std::uint16_t, bool);
template std::uint32_t Z8000Registers::add(std::uint32_t, std::uint32_t, bool);
template std::uint8_t Z8000Registers::subtract(std::uint8_t, std::uint8_t, bool);
template std::uint16_t Z8000Registers::subtract(std::uint16_t, std::uint16_t, bool);
template std::uint32_t Z8000Registers::subtract(std::uint32_t, std::uint32_t, bool);
template void Z8000Registers::compare(std::uint8_t, std::uint8_t);
template void Z8000Registers::compare(std::uint16_t, std::uint16_t);
template void Z8000Registers::compare(std::uint32_t, std::uint32_t);
template std::uint8_t Z8000Registers::increment(std::uint8_t, unsigned);
template std::uint16_t Z8000Registers::increment(std::uint16_t, unsigned);
template std::uint8_t Z8000Registers::decrement(std::uint8_t, unsigned);
template std::uint16_t Z8000Registers::decrement(std::uint16_t, unsigned);
template std::uint8_t Z8000Registers::negate(std::uint8_t);
template std::uint16_t Z8000Registers::negate(std::uint16_t);
template std::uint8_t Z8000Registers::logical(std::uint8_t);
template std::uint16_t Z8000Registers::logical(std::uint16_t);
template std::uint32_t Z8000Registers::logical(std::uint32_t);
template std::uint8_t Z8000Registers::shift(std::uint8_t, int, bool);
template std::uint16_t Z8000Registers::shift(std::uint16_t, int, bool);
template std::uint32_t Z8000Registers::shift(std::uint32_t, int, bool);
template std::uint8_t Z8000Registers::rotate(std::uint8_t, Rotation, bool);
template std::uint16_t Z8000Registers::rotate(std::uint16_t, Rotation, bool);

} // namespace vitrine::devices
