// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/devices/cpu/z8000/z8000.cpp and z8000ops.hxx (BSD-3-Clause, copyright-holders Juergen
//               Buchmueller, Ernesto Corvi)

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// The Z8000's registers, flags and arithmetic: what an instruction does once its operands are there.
//
// The sixteen word registers overlap: byte registers 0 to 7 (RH0 to RH7) are the high halves of R0 to R7 and 8 to 15
// (RL0 to RL7) the low halves; RR0 is R0 with R1, RQ0 is R0 to R3, the high part first.
class Z8000Registers {
public:
  // The flag and control word.
  enum Flag : std::uint16_t {
    kHalfCarry = 0x0004,
    kDecimalAdjust = 0x0008, // the last byte operation was a subtraction
    kParityOverflow = 0x0010,
    kSign = 0x0020,
    kZero = 0x0040,
    kCarry = 0x0080,
    kNonVectoredEnable = 0x0800,
    kVectoredEnable = 0x1000,
    kExtendedUnit = 0x2000, // an extended processing unit is fitted
    kSystem = 0x4000,
    kSegmented = 0x8000,
  };

  [[nodiscard]] std::uint8_t byte_register(unsigned index) const {
    const std::uint16_t word = registers_[index & 7];
    return static_cast<std::uint8_t>((index & 8) == 0 ? word >> 8 : word);
  }
  void set_byte_register(unsigned index, std::uint8_t value) {
    std::uint16_t& word = registers_[index & 7];
    word = static_cast<std::uint16_t>((index & 8) == 0 ? (word & 0x00FF) | (value << 8) : (word & 0xFF00) | value);
  }
  [[nodiscard]] std::uint16_t word_register(unsigned index) const { return registers_[index & 15]; }
  void set_word_register(unsigned index, std::uint16_t value) { registers_[index & 15] = value; }
  [[nodiscard]] std::uint32_t long_register(unsigned index) const {
    const unsigned first = index & 14;
    return static_cast<std::uint32_t>(registers_[first]) << 16 | registers_[first + 1];
  }
  void set_long_register(unsigned index, std::uint32_t value) {
    const unsigned first = index & 14;
    registers_[first] = static_cast<std::uint16_t>(value >> 16);
    registers_[first + 1] = static_cast<std::uint16_t>(value);
  }
  [[nodiscard]] std::uint64_t quad_register(unsigned index) const {
    const unsigned first = index & 12;
    return static_cast<std::uint64_t>(long_register(first)) << 32 | long_register(first + 2);
  }
  void set_quad_register(unsigned index, std::uint64_t value) {
    const unsigned first = index & 12;
    set_long_register(first, static_cast<std::uint32_t>(value >> 32));
    set_long_register(first + 2, static_cast<std::uint32_t>(value));
  }

  [[nodiscard]] std::uint16_t fcw() const { return fcw_; }
  // Writes the FCW with what follows from it: a change between system and normal mode exchanges the stack pointers.
  void set_fcw(std::uint16_t new_value);
  [[nodiscard]] bool segmented() const { return (fcw_ & kSegmented) != 0; }
  [[nodiscard]] bool system_mode() const { return (fcw_ & kSystem) != 0; }
  // The other mode's stack pointer.
  [[nodiscard]] std::uint16_t other_stack_segment() const { return other_stack_segment_; }
  [[nodiscard]] std::uint16_t other_stack_offset() const { return other_stack_offset_; }

protected:
  void clear_registers();
  void sync_registers(emu::StateArchive& archive);

  [[nodiscard]] bool flag(Flag which) const { return (fcw_ & which) != 0; }
  void set_flag(Flag which, bool on) {
    fcw_ = static_cast<std::uint16_t>(on ? fcw_ | which : fcw_ & ~which);
  }
  // One of the sixteen conditions of a jump.
  [[nodiscard]] bool condition(unsigned code) const;

  // ---- arithmetic; Value is std::uint8_t, std::uint16_t or std::uint32_t ----
  template <class Value>
  Value add(Value left, Value right, bool carry = false);
  template <class Value>
  Value subtract(Value left, Value right, bool borrow = false);
  template <class Value>
  void compare(Value left, Value right);
  template <class Value>
  Value increment(Value value, unsigned amount);
  template <class Value>
  Value decrement(Value value, unsigned amount);
  template <class Value>
  Value negate(Value value);
  // The flags of a logical operation or a test: Z and S, and parity for a byte.
  template <class Value>
  Value logical(Value result);
  std::uint8_t decimal_adjust(std::uint8_t value);

  // Shifts by `count` to the left, or to the right if it is negative.
  template <class Value>
  Value shift(Value value, int count, bool arithmetic);
  enum class Rotation : std::uint8_t { Left, Right, LeftThroughCarry, RightThroughCarry };
  template <class Value>
  Value rotate(Value value, Rotation rotation, bool twice);

  std::uint32_t multiply(std::uint16_t left, std::uint16_t right);
  std::uint64_t multiply(std::uint32_t left, std::uint32_t right);
  // The remainder in the result's high half and the quotient in its low one.
  std::uint32_t divide(std::uint32_t dividend, std::uint16_t divisor);
  std::uint64_t divide(std::uint64_t dividend, std::uint32_t divisor);

  std::uint16_t fcw_ = 0;
  std::uint16_t other_stack_segment_ = 0; // NSPSEG
  std::uint16_t other_stack_offset_ = 0;  // NSPOFF

private:
  template <class Value>
  void set_zero_and_sign(Value result);

  std::array<std::uint16_t, 16> registers_{};
};

} // namespace vitrine::devices
