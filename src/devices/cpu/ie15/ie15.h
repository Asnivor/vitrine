// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Sergey Svishchev
// Derived from: MAME @ db241df3f0 src/devices/cpu/ie15/ie15.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// The processor of the 15IE-00-013 terminal, which has no name of its own: a board of TTL chips with an accumulator,
// two banks of sixteen registers, 4K of program and no stack. A subroutine's return address is kept in a register, so
// the registers have the 12 bits of an address, of which the arithmetic uses the low 8. Its zero flag means "all ones".
//
// What it asks of the terminal:
//   std::uint8_t fetch(std::uint16_t address);          // of the 4K
//   std::uint8_t input(int port);                       // 0 to 15, but for 7
//   void output(int port, std::uint8_t value);          // 0 to 13
//   bool flag(int number);                              // 0 to 4: a condition to skip on
//   void set_flag(int number, bool on);                 // 0 to 7, but for 5
template <class Link>
class Ie15 {
public:
  explicit Ie15(Link& link) : link_(link) {}

  void reset() {
    registers_.fill(0);
    counter_ = 0;
    accumulator_ = 0;
    carry_ = false;
    ones_ = false;
    second_bank_ = false;
  }

  // One instruction, which is one clock.
  void step() {
    const std::uint8_t opcode = next_byte();
    const int low = opcode & 0x0F;
    switch (opcode >> 4) {
    case 0x0: { // add
      const int sum = accumulator_ + low_byte(low);
      load(sum & 0xFF);
      carry_ = sum > 0xFF;
      break;
    }
    case 0x1: // jump, to the byte after the one named
      counter_ = static_cast<std::uint16_t>(((low << 8) + link_.fetch(counter_) + 1) & kAddressMask);
      break;
    case 0x2: { // load a register with a byte, and the page that it is on
      const std::uint8_t value = link_.fetch(counter_);
      named(low) = static_cast<std::uint16_t>(value | (counter_ & kPageMask));
      advance();
      break;
    }
    case 0x3:
      load_or_rotate(opcode);
      break;
    case 0x4: { // count a register down, and skip when it was 0
      const auto value = static_cast<std::uint8_t>(named(low) - 1);
      named(low) = value;
      ones_ = value == 0xFF;
      skip_if(ones_);
      break;
    }
    case 0x5:
      count(opcode);
      break;
    case 0x6: // input
      load(low == kNoPort ? 0xFF : link_.input(low));
      break;
    case 0x7: // jump to where a register points
      counter_ = static_cast<std::uint16_t>(named(low) & kAddressMask);
      break;
    case 0x8: // skip if a condition is what bit 3 says
      skip_if(condition(opcode & 7) == ((opcode & 8) != 0));
      break;
    case 0x9:
      load(accumulator_ & low_byte(low));
      break;
    case 0xA:
      load(accumulator_ ^ low_byte(low));
      break;
    case 0xB: // skip if equal
      if (accumulator_ == low_byte(low)) {
        ones_ = true;
        skip_if(true);
      }
      break;
    case 0xC: // a flag off or on; "carry" can only be cleared
      if ((opcode & 7) == kCarryFlag) {
        carry_ = false;
      } else {
        link_.set_flag(opcode & 7, (opcode & 8) != 0);
      }
      break;
    case 0xD:
      load(low_byte(low));
      break;
    case 0xE: // store, with the page that the program is on
      named(low) = static_cast<std::uint16_t>(accumulator_ | (counter_ & kPageMask));
      break;
    default: // output; the last two choose the registers' bank
      if (low >= kSecondBank) {
        second_bank_ = low == kSecondBank;
      } else {
        link_.output(low, accumulator_);
      }
      break;
    }
  }

  [[nodiscard]] std::uint16_t counter() const { return counter_; }
  [[nodiscard]] std::uint8_t accumulator() const { return accumulator_; }
  [[nodiscard]] bool carry() const { return carry_; }
  [[nodiscard]] std::uint16_t register_value(int bank, int number) const {
    return registers_[static_cast<std::size_t>(bank * kBankSize + number)];
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("ie15", 1, [&] {
      archive.sync_array("registers", std::span(registers_));
      archive.sync("counter", counter_);
      archive.sync("accumulator", accumulator_);
      archive.sync("carry", carry_);
      archive.sync("ones", ones_);
      archive.sync("second_bank", second_bank_);
    });
  }

private:
  static constexpr std::uint16_t kAddressMask = 0x0FFF;
  static constexpr std::uint16_t kPageMask = 0x0F00;
  static constexpr int kBankSize = 16;
  static constexpr int kNoPort = 7;
  static constexpr int kCarryFlag = 5;
  static constexpr int kSecondBank = 14;

  void advance() { counter_ = static_cast<std::uint16_t>((counter_ + 1) & kAddressMask); }
  std::uint8_t next_byte() {
    const std::uint8_t value = link_.fetch(counter_);
    advance();
    return value;
  }
  std::uint16_t& named(int number) {
    return registers_[static_cast<std::size_t>((second_bank_ ? kBankSize : 0) + number)];
  }
  [[nodiscard]] std::uint8_t low_byte(int number) { return static_cast<std::uint8_t>(named(number) & 0xFF); }

  void load(int value) {
    accumulator_ = static_cast<std::uint8_t>(value);
    ones_ = accumulator_ == 0xFF;
  }
  void load_or_rotate(std::uint8_t opcode) {
    switch (opcode) {
    case 0x30:
      load(next_byte());
      break;
    case 0x33:
      load(((accumulator_ << 1) | (accumulator_ >> 7)) & 0xFF);
      break;
    case 0x35:
      load(((accumulator_ >> 1) | (accumulator_ << 7)) & 0xFF);
      break;
    default:
      break;
    }
  }
  void count(std::uint8_t opcode) {
    switch (opcode) {
    case 0x50:
    case 0x51:
    case 0x58: {
      const int value = accumulator_ + 1;
      load(value & 0xFF);
      carry_ = value > 0xFF;
      skip_if((opcode == 0x50 && ones_) || (opcode == 0x58 && !ones_));
      break;
    }
    case 0x52:
    case 0x5A:
    case 0x5B: {
      const int value = accumulator_ - 1;
      load(value & 0xFF);
      carry_ = value < 0;
      skip_if((opcode == 0x52 && ones_) || (opcode == 0x5A && !ones_));
      break;
    }
    case 0x5D:
      load(accumulator_ ^ 0xFF);
      break;
    case 0x5F:
      load(0);
      break;
    default:
      break;
    }
  }
  [[nodiscard]] bool condition(int number) {
    switch (number) {
    case 5:
      return (accumulator_ & 0x80) != 0;
    case 6:
      return carry_;
    case 7:
      return false;
    default:
      return link_.flag(number);
    }
  }
  // Over an instruction, and over its second byte if it has one.
  void skip_if(bool skip) {
    if (!skip) {
      return;
    }
    const int group = next_byte() >> 4;
    if (group >= 1 && group <= 3) {
      advance();
    }
  }

  Link& link_;
  std::array<std::uint16_t, 2 * kBankSize> registers_{};
  std::uint16_t counter_ = 0;
  std::uint8_t accumulator_ = 0;
  bool carry_ = false;
  bool ones_ = false;
  bool second_bank_ = false;
};

} // namespace vitrine::devices
