// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/mm57109/decimal.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// National Semiconductor's MM57109 number-oriented processor of 1977: a scientific calculator without its keys. The
// computer gives it the keys as six-bit instructions, and it puts the digits of its result out one after the other.
//
// The wiring is that of a peripheral on a bus, as in the data sheet's figure 13: the computer's write() puts a word on
// the instruction lines and lets HOLD go, and the chip takes it at its next RDY.
class Mm57109 {
public:
  static constexpr int kClocksPerCycle = 4; // of its oscillator, 400 kHz at most
  static constexpr int kNominalHz = 400'000 / kClocksPerCycle;
  static constexpr int kDigits = 8;

  enum Instruction : std::uint8_t {
    kPoint = 0x0A,
    kEnterExponent = 0x0B,
    kChangeSign = 0x0C,
    kPi = 0x0D,
    kReadDigit = 0x0E,
    kHalt = 0x0F,
    kTestCondition = 0x10,
    kTestZero = 0x11,
    kTestNegative = 0x12,
    kTestFraction = 0x13,
    kTestError = 0x14,
    kJump = 0x15,
    kOut = 0x16,
    kIn = 0x17,
    kSetDigitCount = 0x18,
    kIncrementBranch = 0x19,
    kDecrementBranch = 0x1A,
    kExchangeMemory = 0x1B,
    kMemoryStore = 0x1C,
    kMemoryRecall = 0x1D,
    kLeftShift = 0x1E,
    kRightShift = 0x1F,
    kInverse = 0x20,
    kEnter = 0x21,
    kToggleMode = 0x22,
    kRoll = 0x23,
    kSine = 0x24,
    kCosine = 0x25,
    kTangent = 0x26,
    kSetFlag1 = 0x27,
    kPulseFlag1 = 0x28,
    kSetFlag2 = 0x29,
    kPulseFlag2 = 0x2A,
    kClearError = 0x2B,
    kToDegrees = 0x2C,
    kToRadians = 0x2D,
    kPop = 0x2E,
    kMasterClear = 0x2F,
    kExchangeY = 0x30,
    kExponential = 0x31,
    kTenToX = 0x32,
    kSquare = 0x33,
    kSquareRoot = 0x34,
    kNaturalLog = 0x35,
    kLog = 0x36,
    kReciprocal = 0x37,
    kPower = 0x38,
    kAdd = 0x39,
    kSubtract = 0x3A,
    kMultiply = 0x3B,
    kDivide = 0x3C,
    kPulseWrite1 = 0x3D,
    kPulseWrite2 = 0x3E,
    kNoOperation = 0x3F,
  };

  // A register. The decimal point follows the first digit, which isn't zero unless the number is.
  struct Number {
    std::array<std::uint8_t, kDigits> digits{};
    std::int32_t exponent = 0;
    bool negative = false;

    [[nodiscard]] bool zero() const;
    [[nodiscard]] mm57109::Decimal value() const;
  };

  // The POR input. The chip starts when it goes low again.
  void set_reset(bool level);
  void write(std::uint8_t word);
  void run(int cycles);

  // RDY: waiting for a word.
  [[nodiscard]] bool ready() const { return waiting_ && !pending_; }
  [[nodiscard]] bool error() const { return error_; }
  [[nodiscard]] bool flag1() const { return flag1_; }
  [[nodiscard]] bool flag2() const { return flag2_; }
  // DO1 to DO4, and the latch that the R/W pulse of each digit sets.
  [[nodiscard]] std::uint8_t output() const { return output_; }
  [[nodiscard]] bool strobed() const { return strobe_; }
  void clear_strobe() { strobe_ = false; }
  // BR, for the test before the last: whether the branch was to be taken.
  [[nodiscard]] bool branch() const { return branch_; }

  enum Register : std::uint8_t { kX, kY, kZ, kT, kM };
  [[nodiscard]] const Number& number(Register which) const { return registers_[which]; }

  void sync_state(emu::StateArchive& archive);

private:
  using Decimal = mm57109::Decimal;

  void take(std::uint8_t word);
  void execute(std::uint8_t word);
  void second_word(std::uint8_t first, std::uint8_t word);
  void inverse(std::uint8_t word);
  void function(std::uint8_t word);
  void start_output();
  void master_clear();

  void enter(std::uint8_t word);
  void enter_digit(int digit);
  void end_entry();
  void push();
  void pop();
  void store(Register where, const Decimal& value);
  void store_power_of_ten(const Decimal& power); // in X
  void fail() { error_ = true; }

  std::array<Number, 5> registers_{};
  bool scientific_ = false;
  std::int32_t digit_count_ = kDigits;
  std::uint8_t link_ = 0; // the digit that a left shift saves

  // Number entry
  bool entering_ = false;
  bool pushed_ = false; // by ENTER: the number that follows takes X's place
  bool exponent_entry_ = false;
  bool exponent_negative_ = false;
  std::int32_t entered_exponent_ = 0;
  bool point_ = false;
  std::int32_t entered_ = 0; // digits of the mantissa
  std::int32_t integers_ = 0;

  bool reset_ = false;
  bool waiting_ = false; // at RDY
  bool pending_ = false; // HOLD is low: a word has been written
  std::uint8_t word_ = 0;
  std::uint8_t first_ = 0;        // of a two-word instruction, whose second word comes next
  std::int32_t idle_words_ = 0;   // RDY pulses after a reset, whose words it doesn't look at
  std::int32_t busy_ = 0;         // cycles until RDY, or the next digit
  std::array<std::uint8_t, 12> out_{};
  std::int32_t out_count_ = 0;
  std::int32_t out_next_ = 0;

  std::uint8_t output_ = 0;
  bool strobe_ = false;
  bool error_ = false;
  bool flag1_ = false;
  bool flag2_ = false;
  bool branch_ = false;
};

} // namespace vitrine::devices
