// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Hitachi's H8/300: eight registers of 16 bits, or sixteen of eight, and an address space of 64K. Written from the
// programming manual of the H8/300L and the hardware manual of the H8/330.
//
// `Machine` has:
//   std::uint8_t h8_read(std::uint16_t address);
//   void h8_write(std::uint16_t address, std::uint8_t value);
//   std::uint16_t h8_read_word(std::uint16_t address);              // even
//   void h8_write_word(std::uint16_t address, std::uint16_t value); // even
//   int h8_states(std::uint16_t address, bool word);                // how long such an access takes
template <typename Machine>
class H8300 {
public:
  enum Flag : std::uint8_t {
    kMask = 0x80, // no interrupts
    kUser1 = 0x40,
    kHalf = 0x20,
    kUser2 = 0x10,
    kNegative = 0x08,
    kZero = 0x04,
    kOverflow = 0x02,
    kCarry = 0x01
  };

  explicit H8300(Machine& machine) : machine_(machine) {}

  // The registers keep what they had.
  void reset() {
    ccr_ |= kMask;
    pc_ = machine_.h8_read_word(0);
    sleeping_ = false;
    held_off_ = true; // the first instruction, which sets the stack pointer, always comes through
  }
  void power_on() {
    registers_.fill(0);
    ccr_ = kMask;
    reset();
  }

  [[nodiscard]] std::uint16_t pc() const { return pc_; }
  void set_pc(std::uint16_t pc) { pc_ = static_cast<std::uint16_t>(pc & 0xFFFE); }
  [[nodiscard]] std::uint8_t ccr() const { return ccr_; }
  void set_ccr(std::uint8_t value) { ccr_ = value; }
  [[nodiscard]] std::uint16_t reg(std::size_t index) const { return registers_[index & 7]; }
  void set_reg(std::size_t index, std::uint16_t value) { registers_[index & 7] = value; }
  [[nodiscard]] bool sleeping() const { return sleeping_; }

  // Whether an interrupt gets in before the next instruction.
  [[nodiscard]] bool accepts() const { return (ccr_ & kMask) == 0 && !held_off_; }
  // One through vector `number`. Returns the states.
  int interrupt(unsigned number) {
    constexpr int kDecision = 2, kInternal = 4;
    states_ = kDecision + kInternal;
    sleeping_ = false;
    push(pc_);
    push(static_cast<std::uint16_t>(ccr_ << 8 | ccr_));
    ccr_ |= kMask;
    pc_ = static_cast<std::uint16_t>(read_word(static_cast<std::uint16_t>(number * 2)) & 0xFFFE);
    refill(2);
    return states_;
  }

  // One instruction. Returns its states.
  int step() {
    states_ = 0;
    held_off_ = false;
    const std::uint16_t code = fetch();
    const auto second = static_cast<std::uint8_t>(code & 0xFF);
    const auto op = static_cast<std::uint8_t>(code >> 8);
    switch (op >> 4) {
    case 0x0:
      group_0(op, second);
      break;
    case 0x1:
      group_1(op, second);
      break;
    case 0x2:
      set_byte(op, moved(read(short_address(second))));
      break;
    case 0x3:
      write(short_address(second), moved(byte(op)));
      break;
    case 0x4:
      refill(1);
      if (condition(op & 15)) {
        pc_ = relative(second);
      }
      break;
    case 0x5:
      group_5(op, second);
      break;
    case 0x6:
      group_6(op, second);
      break;
    case 0x7:
      group_7(op, second);
      break;
    case 0x8:
      set_byte(op, add(byte(op), second, 0));
      break;
    case 0x9:
      set_byte(op, add_extended(byte(op), second));
      break;
    case 0xA:
      subtract(byte(op), second, 0);
      break;
    case 0xB:
      set_byte(op, subtract_extended(byte(op), second));
      break;
    case 0xC:
      set_byte(op, moved(static_cast<std::uint8_t>(byte(op) | second)));
      break;
    case 0xD:
      set_byte(op, moved(static_cast<std::uint8_t>(byte(op) ^ second)));
      break;
    case 0xE:
      set_byte(op, moved(static_cast<std::uint8_t>(byte(op) & second)));
      break;
    default:
      set_byte(op, moved(second));
      break;
    }
    return states_;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("h8300", 1, [&] {
      archive.sync_array("registers", std::span(registers_));
      archive.sync("pc", pc_);
      archive.sync("ccr", ccr_);
      archive.sync("sleeping", sleeping_);
      archive.sync("held_off", held_off_);
    });
  }

private:
  static constexpr std::uint8_t kResult = kNegative | kZero | kOverflow;

  // ---- the bus ----
  std::uint8_t read(std::uint16_t address) {
    states_ += machine_.h8_states(address, false);
    return machine_.h8_read(address);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    states_ += machine_.h8_states(address, false);
    machine_.h8_write(address, value);
  }
  // A word's address loses its lowest bit.
  std::uint16_t read_word(std::uint16_t address) {
    address &= 0xFFFE;
    states_ += machine_.h8_states(address, true);
    return machine_.h8_read_word(address);
  }
  void write_word(std::uint16_t address, std::uint16_t value) {
    address &= 0xFFFE;
    states_ += machine_.h8_states(address, true);
    machine_.h8_write_word(address, value);
  }
  std::uint16_t fetch() {
    const std::uint16_t code = read_word(pc_);
    pc_ = static_cast<std::uint16_t>(pc_ + 2);
    return code;
  }
  // The words that are fetched after a jump in place of those that were on their way.
  void refill(int words) { states_ += words * machine_.h8_states(pc_, true); }
  void push(std::uint16_t value) {
    registers_[7] = static_cast<std::uint16_t>(registers_[7] - 2);
    write_word(registers_[7], value);
  }
  std::uint16_t pop() {
    const std::uint16_t value = read_word(registers_[7]);
    registers_[7] = static_cast<std::uint16_t>(registers_[7] + 2);
    return value;
  }

  static constexpr std::uint16_t short_address(std::uint8_t low) { return static_cast<std::uint16_t>(0xFF00 | low); }
  [[nodiscard]] std::uint16_t relative(std::uint8_t distance) const {
    return static_cast<std::uint16_t>((pc_ + static_cast<std::int8_t>(distance)) & 0xFFFE);
  }

  // ---- the registers: 0 to 7 are the high halves, 8 to 15 the low ones ----
  [[nodiscard]] std::uint8_t byte(unsigned index) const {
    const std::uint16_t whole = registers_[index & 7];
    return static_cast<std::uint8_t>((index & 8) != 0 ? whole : whole >> 8);
  }
  void set_byte(unsigned index, std::uint8_t value) {
    std::uint16_t& whole = registers_[index & 7];
    whole = static_cast<std::uint16_t>((index & 8) != 0 ? (whole & 0xFF00) | value : (whole & 0x00FF) | value << 8);
  }

  // ---- flags ----
  void set_flags(unsigned changed, unsigned value) {
    ccr_ = static_cast<std::uint8_t>((ccr_ & ~changed) | (value & changed));
  }
  static constexpr unsigned zero_sign(unsigned value, unsigned top) {
    return ((value & (top * 2 - 1)) == 0 ? kZero : 0U) | ((value & top) != 0 ? kNegative : 0U);
  }
  std::uint8_t moved(std::uint8_t value) {
    set_flags(kResult, zero_sign(value, 0x80));
    return value;
  }
  std::uint16_t moved_word(std::uint16_t value) {
    set_flags(kResult, zero_sign(value, 0x8000));
    return value;
  }
  // The flags of a sum or a difference of `top * 2 - 1` at most.
  void sum_flags(unsigned first, unsigned second, unsigned result, unsigned top, bool minus) {
    const unsigned half = top >> 3;
    unsigned flags = zero_sign(result, top);
    flags |= (result & top * 2) != 0 ? kCarry : 0U;
    flags |= ((first ^ second ^ result) & half) != 0 ? kHalf : 0U;
    flags |= ((minus ? first ^ second : ~(first ^ second)) & (first ^ result) & top) != 0 ? kOverflow : 0U;
    set_flags(kResult | kCarry | kHalf, flags);
  }
  std::uint8_t add(std::uint8_t first, std::uint8_t second, unsigned carry) {
    const unsigned result = first + second + carry;
    sum_flags(first, second, result, 0x80, false);
    return static_cast<std::uint8_t>(result);
  }
  std::uint8_t subtract(std::uint8_t first, std::uint8_t second, unsigned carry) {
    const unsigned result = static_cast<unsigned>(first) - second - carry;
    sum_flags(first, second, result, 0x80, true);
    return static_cast<std::uint8_t>(result);
  }
  // Those with the carry leave Z as it was when nothing is left, for numbers of several bytes.
  std::uint8_t add_extended(std::uint8_t first, std::uint8_t second) {
    const unsigned zero = ccr_ & kZero;
    const std::uint8_t result = add(first, second, ccr_ & kCarry);
    keep_zero(zero);
    return result;
  }
  std::uint8_t subtract_extended(std::uint8_t first, std::uint8_t second) {
    const unsigned zero = ccr_ & kZero;
    const std::uint8_t result = subtract(first, second, ccr_ & kCarry);
    keep_zero(zero);
    return result;
  }
  void keep_zero(unsigned zero) {
    if ((ccr_ & kZero) != 0) {
      set_flags(kZero, zero);
    }
  }
  std::uint16_t add_word(std::uint16_t first, std::uint16_t second) {
    const unsigned result = static_cast<unsigned>(first) + second;
    sum_flags(first, second, result, 0x8000, false);
    return static_cast<std::uint16_t>(result);
  }
  std::uint16_t subtract_word(std::uint16_t first, std::uint16_t second) {
    const unsigned result = static_cast<unsigned>(first) - second;
    sum_flags(first, second, result, 0x8000, true);
    return static_cast<std::uint16_t>(result);
  }

  std::uint8_t adjust_sum(std::uint8_t value) {
    const unsigned low = (ccr_ & kHalf) != 0 || (value & 15) > 9 ? 0x06U : 0U;
    const unsigned high = (ccr_ & kCarry) != 0 || value > 0x99 ? 0x60U : 0U;
    const auto result = static_cast<std::uint8_t>(value + low + high);
    set_flags(kNegative | kZero | kCarry, zero_sign(result, 0x80) | (high != 0 ? kCarry : 0U));
    return result;
  }
  std::uint8_t adjust_difference(std::uint8_t value) {
    const unsigned less = ((ccr_ & kHalf) != 0 ? 0x06U : 0U) + ((ccr_ & kCarry) != 0 ? 0x60U : 0U);
    const auto result = static_cast<std::uint8_t>(value - less);
    set_flags(kNegative | kZero, zero_sign(result, 0x80));
    return result;
  }

  // SHLL SHAL SHLR SHAR ROTXL ROTL ROTXR ROTR
  std::uint8_t shifted(unsigned kind, std::uint8_t value) {
    const unsigned carry = ccr_ & kCarry;
    const bool right = (kind & 2) != 0;
    const unsigned out = right ? value & 1U : value >> 7U;
    unsigned in = 0;
    switch (kind) {
    case 3: // SHAR keeps the sign
      in = value >> 7U;
      break;
    case 4:
    case 6:
      in = carry;
      break;
    case 5:
    case 7:
      in = out;
      break;
    default:
      break;
    }
    const auto result = static_cast<std::uint8_t>(right ? value >> 1U | in << 7U : value << 1U | in);
    const bool overflow = kind == 1 && ((value ^ result) & 0x80) != 0; // only SHAL has one
    set_flags(kResult | kCarry, zero_sign(result, 0x80) | out | (overflow ? kOverflow : 0U));
    return result;
  }

  [[nodiscard]] bool condition(unsigned code) const {
    const bool carry = (ccr_ & kCarry) != 0, zero = (ccr_ & kZero) != 0;
    const bool less = ((ccr_ & kNegative) != 0) != ((ccr_ & kOverflow) != 0);
    bool unless = false;
    switch (code >> 1) {
    case 1:
      unless = carry || zero;
      break;
    case 2:
      unless = carry;
      break;
    case 3:
      unless = zero;
      break;
    case 4:
      unless = (ccr_ & kOverflow) != 0;
      break;
    case 5:
      unless = (ccr_ & kNegative) != 0;
      break;
    case 6:
      unless = less;
      break;
    case 7:
      unless = zero || less;
      break;
    default: // always, and never
      break;
    }
    return unless == ((code & 1) != 0);
  }

  // ---- the groups, by the first four bits ----
  void group_0(unsigned op, std::uint8_t second) {
    const unsigned from = second >> 4, to = second & 15;
    switch (op) {
    case 0x01:
      sleeping_ = true;
      break;
    case 0x02:
      set_byte(to, ccr_);
      break;
    case 0x03:
      load_ccr(byte(to));
      break;
    case 0x04:
      load_ccr(static_cast<std::uint8_t>(ccr_ | second));
      break;
    case 0x05:
      load_ccr(static_cast<std::uint8_t>(ccr_ ^ second));
      break;
    case 0x06:
      load_ccr(static_cast<std::uint8_t>(ccr_ & second));
      break;
    case 0x07:
      load_ccr(second);
      break;
    case 0x08:
      set_byte(to, add(byte(to), byte(from), 0));
      break;
    case 0x09:
      set_reg(to, add_word(reg(to), reg(from)));
      break;
    case 0x0A: {
      const auto result = static_cast<std::uint8_t>(byte(to) + 1);
      set_flags(kResult, zero_sign(result, 0x80) | (result == 0x80 ? kOverflow : 0U));
      set_byte(to, result);
      break;
    }
    case 0x0B: // ADDS, without flags
      set_reg(to, static_cast<std::uint16_t>(reg(to) + ((second & 0x80) != 0 ? 2 : 1)));
      break;
    case 0x0C:
      set_byte(to, moved(byte(from)));
      break;
    case 0x0D:
      set_reg(to, moved_word(reg(from)));
      break;
    case 0x0E:
      set_byte(to, add_extended(byte(to), byte(from)));
      break;
    case 0x0F:
      set_byte(to, adjust_sum(byte(to)));
      break;
    default: // NOP
      break;
    }
  }
  void load_ccr(std::uint8_t value) {
    ccr_ = value;
    held_off_ = true;
  }

  void group_1(unsigned op, std::uint8_t second) {
    const unsigned from = second >> 4, to = second & 15;
    switch (op) {
    case 0x10:
    case 0x11:
    case 0x12:
    case 0x13:
      set_byte(to, shifted((op & 3) << 1 | second >> 7, byte(to)));
      break;
    case 0x14:
      set_byte(to, moved(static_cast<std::uint8_t>(byte(to) | byte(from))));
      break;
    case 0x15:
      set_byte(to, moved(static_cast<std::uint8_t>(byte(to) ^ byte(from))));
      break;
    case 0x16:
      set_byte(to, moved(static_cast<std::uint8_t>(byte(to) & byte(from))));
      break;
    case 0x17:
      set_byte(to, (second & 0x80) != 0 ? subtract(0, byte(to), 0) : moved(static_cast<std::uint8_t>(~byte(to))));
      break;
    case 0x18:
      set_byte(to, subtract(byte(to), byte(from), 0));
      break;
    case 0x19:
      set_reg(to, subtract_word(reg(to), reg(from)));
      break;
    case 0x1A: {
      const auto result = static_cast<std::uint8_t>(byte(to) - 1);
      set_flags(kResult, zero_sign(result, 0x80) | (result == 0x7F ? kOverflow : 0U));
      set_byte(to, result);
      break;
    }
    case 0x1B: // SUBS
      set_reg(to, static_cast<std::uint16_t>(reg(to) - ((second & 0x80) != 0 ? 2 : 1)));
      break;
    case 0x1C:
      subtract(byte(to), byte(from), 0);
      break;
    case 0x1D:
      subtract_word(reg(to), reg(from));
      break;
    case 0x1E:
      set_byte(to, subtract_extended(byte(to), byte(from)));
      break;
    default:
      set_byte(to, adjust_difference(byte(to)));
      break;
    }
  }

  void group_5(unsigned op, std::uint8_t second) {
    constexpr int kProduct = 12, kInternal = 2;
    const unsigned from = second >> 4, to = second & 7;
    switch (op) {
    case 0x50:
      set_reg(to, static_cast<std::uint16_t>((reg(to) & 0xFF) * byte(from)));
      states_ += kProduct;
      break;
    case 0x51:
      divide(to, byte(from));
      states_ += kProduct;
      break;
    case 0x54: // RTS
      pc_ = static_cast<std::uint16_t>(pop() & 0xFFFE);
      states_ += kInternal;
      refill(1);
      break;
    case 0x55: { // BSR
      const std::uint16_t target = relative(second);
      push(pc_);
      pc_ = target;
      refill(1);
      break;
    }
    case 0x56: // RTE
      ccr_ = static_cast<std::uint8_t>(pop() >> 8);
      pc_ = static_cast<std::uint16_t>(pop() & 0xFFFE);
      states_ += kInternal;
      refill(1);
      break;
    case 0x59:
    case 0x5A:
    case 0x5B:
    case 0x5D:
    case 0x5E:
    case 0x5F:
      jump(op, second);
      break;
    default:
      break;
    }
  }
  void divide(unsigned to, std::uint8_t divisor) {
    set_flags(kNegative | kZero, zero_sign(divisor, 0x80));
    if (divisor != 0) {
      const unsigned whole = reg(to);
      set_reg(to, static_cast<std::uint16_t>((whole % divisor) << 8 | (whole / divisor & 0xFF)));
    }
  }
  // To where a register, the next word or a place in the first 256 bytes says.
  void jump(unsigned op, std::uint8_t second) {
    const bool call = (op & 4) != 0;
    const unsigned kind = op & 3;
    std::uint16_t target = 0;
    if (kind == 1) {
      target = reg(second >> 4);
      refill(1);
    } else if (kind == 2) {
      target = fetch();
    } else {
      target = read_word(second);
      refill(1);
    }
    states_ += (kind == 2 || (kind == 3 && !call)) ? 2 : 0;
    if (call) {
      push(pc_);
    }
    pc_ = static_cast<std::uint16_t>(target & 0xFFFE);
  }

  void group_6(unsigned op, std::uint8_t second) {
    if (op < 0x64 || op == 0x67) {
      bit_on_register(op, second);
      return;
    }
    if (op < 0x68) {
      return;
    }
    const bool word = (op & 1) != 0, store = (second & 0x80) != 0;
    const unsigned pointer = second >> 4 & 7, data = second & 15;
    const auto size = static_cast<std::uint16_t>(word ? 2 : 1);
    constexpr int kStep = 2; // what counting the pointer takes
    std::uint16_t address = reg(pointer);
    // What is stored is read before the pointer goes down.
    const auto value = static_cast<std::uint16_t>(word ? reg(data) : byte(data));
    switch (op >> 1 & 3) {
    case 1:
      address = fetch();
      break;
    case 2:
      if (store) {
        address = static_cast<std::uint16_t>(address - size);
        set_reg(pointer, address);
      } else {
        set_reg(pointer, static_cast<std::uint16_t>(address + size));
      }
      states_ += kStep;
      break;
    case 3:
      address = static_cast<std::uint16_t>(address + fetch());
      break;
    default:
      break;
    }
    if (store) {
      word ? write_word(address, moved_word(value)) : write(address, moved(static_cast<std::uint8_t>(value)));
    } else if (word) {
      set_reg(data, moved_word(read_word(address)));
    } else {
      set_byte(data, moved(read(address)));
    }
  }

  void group_7(unsigned op, std::uint8_t second) {
    if (op < 0x78) {
      bit_on_register(op, second);
    } else if (op == 0x79) {
      set_reg(second & 7, moved_word(fetch()));
    } else if (op == 0x7B) {
      move_block();
    } else if (op >= 0x7C) {
      const std::uint16_t address = op < 0x7E ? reg(second >> 4) : short_address(second);
      const std::uint16_t code = fetch();
      const std::uint8_t old = read(address);
      const std::uint8_t value = bit_operation(code >> 8, static_cast<std::uint8_t>(code & 0xFF), old);
      if ((op & 1) != 0) { // these are the ones that write
        write(address, value);
      }
    }
  }
  // EEPMOV: R4L bytes from R5 on to R6 on. No interrupt gets in.
  void move_block() {
    fetch();
    unsigned count = reg(4) & 0xFFU;
    states_ += machine_.h8_states(reg(5), false) + machine_.h8_states(reg(6), false);
    for (; count != 0; --count) {
      write(reg(6), read(reg(5)));
      set_reg(5, static_cast<std::uint16_t>(reg(5) + 1));
      set_reg(6, static_cast<std::uint16_t>(reg(6) + 1));
    }
    set_byte(kR4Low, 0);
  }
  static constexpr unsigned kR4Low = 12;

  void bit_on_register(unsigned op, std::uint8_t second) {
    set_byte(second & 15, bit_operation(op, second, byte(second & 15)));
  }
  // The bit's number is in the instruction from 70h on and for BST, in a register before that. Returns the byte as it
  // is afterwards.
  std::uint8_t bit_operation(unsigned op, std::uint8_t second, std::uint8_t value) {
    const unsigned number = (op >= 0x70 || op == 0x67 ? second >> 4U : byte(second >> 4)) & 7U;
    const unsigned bit = 1U << number;
    const bool inverted = (second & 0x80) != 0;
    const unsigned found = ((value & bit) != 0) != inverted ? 1U : 0U;
    const unsigned carry = ccr_ & kCarry;
    switch (op) {
    case 0x60:
    case 0x70:
      return static_cast<std::uint8_t>(value | bit);
    case 0x61:
    case 0x71:
      return static_cast<std::uint8_t>(value ^ bit);
    case 0x62:
    case 0x72:
      return static_cast<std::uint8_t>(value & ~bit);
    case 0x63:
    case 0x73:
      set_flags(kZero, (value & bit) == 0 ? kZero : 0U);
      break;
    case 0x67:
      return static_cast<std::uint8_t>((carry != 0) != inverted ? value | bit : value & ~bit);
    case 0x74:
      set_flags(kCarry, carry | found);
      break;
    case 0x75:
      set_flags(kCarry, carry ^ found);
      break;
    case 0x76:
      set_flags(kCarry, carry & found);
      break;
    case 0x77:
      set_flags(kCarry, found);
      break;
    default:
      break;
    }
    return value;
  }

  Machine& machine_;
  std::array<std::uint16_t, 8> registers_{};
  std::uint16_t pc_ = 0;
  std::uint8_t ccr_ = kMask;
  bool sleeping_ = false;
  bool held_off_ = false; // the instruction before this one loaded the flags
  int states_ = 0;
};

} // namespace vitrine::devices
