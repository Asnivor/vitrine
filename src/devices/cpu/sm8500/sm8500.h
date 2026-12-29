// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (c) Wilbert Pol
// Derived from: MAME @ db241df3f0 src/devices/cpu/sm8500/ (sm8500.cpp, sm85ops.h)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// Sharp's SM85CPU, the processor of the SM8500 series and the SM8521: eight registers of eight bits that are a piece of
// its memory, sixteen more, and an address space of 64K whose first 128 bytes are there twice: as RAM, and as a file of
// registers that some instructions name directly.
//
// `Machine` has:
//   std::uint8_t sm8500_read(std::uint16_t address);              // memory; under 80h the RAM below the file
//   void sm8500_write(std::uint16_t address, std::uint8_t value);
//   std::uint8_t sm8500_read_file(std::uint8_t index);            // 10h to 7Fh, but for what this class keeps
//   void sm8500_write_file(std::uint8_t index, std::uint8_t value);
//   void sm8500_stop();                                           // the STOP instruction, which also changes the clock
template <typename Machine>
class Sm8500 {
public:
  enum Flag : std::uint8_t {
    kCarry = 0x80,
    kZero = 0x40,
    kSign = 0x20,
    kOverflow = 0x10,
    kDecimal = 0x08, // the last sum was a subtraction
    kHalf = 0x04,
    kBit = 0x02,
    kEnable = 0x01
  };
  static constexpr std::uint16_t kStart = 0x1020;
  static constexpr std::uint16_t kIllegal = 0x101E; // the vector that it shares with the NMI

  explicit Sm8500(Machine& machine) : machine_(machine) {}

  void reset() {
    pc_ = kStart;
    ps0_ = 0;
    ps1_ = 0;
    sys_ = 0;
    sp_ = 0;
    halted_ = false;
  }

  [[nodiscard]] std::uint16_t pc() const { return pc_; }
  void set_pc(std::uint16_t pc) { pc_ = pc; }
  [[nodiscard]] std::uint16_t sp() const { return sp_; }
  void set_sp(std::uint16_t sp) { sp_ = sp; }
  [[nodiscard]] std::uint8_t ps0() const { return ps0_; }
  void set_ps0(std::uint8_t value) { ps0_ = value; }
  [[nodiscard]] std::uint8_t ps1() const { return ps1_; }
  void set_ps1(std::uint8_t value) { ps1_ = value; }
  [[nodiscard]] std::uint8_t sys() const { return sys_; }
  [[nodiscard]] unsigned mask() const { return ps0_ & 7U; }
  [[nodiscard]] bool enabled() const { return (ps1_ & kEnable) != 0; }
  [[nodiscard]] bool halted() const { return halted_; }
  void wake() { halted_ = false; }

  // Where a general register, 0 to 15, is in the memory.
  [[nodiscard]] std::uint16_t place(unsigned index) const { return static_cast<std::uint16_t>((ps0_ & 0xF8) + index); }

  // The register file, by what an instruction names.
  std::uint8_t file(std::uint8_t index) {
    if (index < 0x10) {
      return machine_.sm8500_read(place(index));
    }
    switch (index) {
    case kSys:
      return sys_;
    case kSph:
      return static_cast<std::uint8_t>(sp_ >> 8);
    case kSpl:
      return static_cast<std::uint8_t>(sp_);
    case kPs0:
      return ps0_;
    case kPs1:
      return ps1_;
    default:
      return index < 0x80 ? machine_.sm8500_read_file(index) : machine_.sm8500_read(index);
    }
  }
  void set_file(std::uint8_t index, std::uint8_t value) {
    if (index < 0x10) {
      machine_.sm8500_write(place(index), value);
      return;
    }
    switch (index) {
    case kSys:
      sys_ = value;
      break;
    case kSph:
      sp_ = static_cast<std::uint16_t>(value << 8 | (sp_ & 0xFF));
      break;
    case kSpl:
      sp_ = static_cast<std::uint16_t>((sp_ & 0xFF00) | value);
      break;
    case kPs0:
      ps0_ = value;
      break;
    case kPs1:
      ps1_ = value;
      break;
    default:
      index < 0x80 ? machine_.sm8500_write_file(index, value) : machine_.sm8500_write(index, value);
      break;
    }
  }

  // An interrupt through `vector`. Returns the cycles.
  int interrupt(std::uint16_t vector) {
    halted_ = false;
    push_pc();
    push(ps1_);
    ps1_ &= static_cast<std::uint8_t>(~kEnable);
    pc_ = read_word(vector);
    return wide_stack() ? 14 : 12;
  }

  // One instruction. Returns its cycles.
  int step() {
    const std::uint8_t op = fetch();
    switch (op >> 4) {
    case 0x0:
      return unary_file(op & 15);
    case 0x1:
      return group_10(op);
    case 0x2:
      return group_20(op);
    case 0x3:
      return group_30(op);
    case 0x4:
      return group_40(op);
    case 0x5:
      return group_50(op);
    case 0x6:
      return wide_sum(op);
    case 0x7:
      return group_70(op);
    case 0x8: { // BBC and BBS
      const bool set = (file(fetch()) >> (op & 7) & 1) != 0;
      return branch(set == ((op & 8) != 0), 10, 6);
    }
    case 0x9: {
      const std::uint16_t target = fetch_word();
      if (condition(op & 15)) {
        pc_ = target;
      }
      return 6;
    }
    case 0xA: { // BCLR and BSET
      const std::uint8_t index = fetch();
      const std::uint8_t bit = bit_of(op);
      const std::uint8_t old = file(index);
      set_file(index, static_cast<std::uint8_t>((op & 8) != 0 ? old | bit : old & ~bit));
      return 4;
    }
    case 0xB: {
      const std::uint8_t index = fetch();
      if ((op & 8) == 0) {
        set_file(op & 7, file(index));
      } else {
        set_file(index, file(op & 7));
      }
      return 4;
    }
    case 0xC: { // a constant into one of the first registers, or into the interrupts' and the ports'
      const std::uint8_t value = fetch();
      set_file(static_cast<std::uint8_t>((op & 8) != 0 ? 0x10 + (op & 7) : op & 7), value);
      return 4;
    }
    case 0xD:
      return branch(condition(op & 15), 8, 4);
    case 0xE: { // CALS
      const auto target = static_cast<std::uint16_t>(0x1000 | (op & 15) << 8 | fetch());
      push_pc();
      pc_ = target;
      return wide_stack() ? 12 : 9;
    }
    default:
      return control(op);
    }
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("sm8500", 1, [&] {
      archive.sync("pc", pc_);
      archive.sync("sp", sp_);
      archive.sync("ps0", ps0_);
      archive.sync("ps1", ps1_);
      archive.sync("sys", sys_);
      archive.sync("halted", halted_);
    });
  }

private:
  enum File : std::uint8_t { kSys = 0x19, kSph = 0x1C, kSpl = 0x1D, kPs0 = 0x1E, kPs1 = 0x1F };
  enum Sum : unsigned { kCmp, kAdd, kSub, kAdc, kSbc, kAnd, kOr, kXor, kMove };
  static constexpr int kIllegalCycles = 4;

  // The pairs in the order in which three bits name them.
  static constexpr std::array<std::uint8_t, 8> kPairs = {0, 8, 2, 10, 4, 12, 6, 14};

  static constexpr std::uint8_t bit_of(unsigned number) { return static_cast<std::uint8_t>(1U << (number & 7)); }

  std::uint8_t fetch() { return machine_.sm8500_read(pc_++); }
  std::uint16_t fetch_word() {
    const std::uint8_t high = fetch();
    return static_cast<std::uint16_t>(high << 8 | fetch());
  }
  std::uint16_t read_word(std::uint16_t address) {
    const std::uint8_t high = machine_.sm8500_read(address);
    return static_cast<std::uint16_t>(high << 8 | machine_.sm8500_read(static_cast<std::uint16_t>(address + 1)));
  }
  void write_word(std::uint16_t address, std::uint16_t value) {
    machine_.sm8500_write(address, static_cast<std::uint8_t>(value >> 8));
    machine_.sm8500_write(static_cast<std::uint16_t>(address + 1), static_cast<std::uint8_t>(value));
  }
  std::uint16_t file_word(std::uint8_t index) {
    const std::uint8_t high = file(index);
    return static_cast<std::uint16_t>(high << 8 | file(static_cast<std::uint8_t>(index + 1)));
  }
  void set_file_word(std::uint8_t index, std::uint16_t value) {
    set_file(index, static_cast<std::uint8_t>(value >> 8));
    set_file(static_cast<std::uint8_t>(index + 1), static_cast<std::uint8_t>(value));
  }

  // ---- the stack ----
  [[nodiscard]] bool wide_stack() const { return (sys_ & 0x40) != 0; }
  void push(std::uint8_t value) {
    const auto next = static_cast<std::uint16_t>(sp_ - 1);
    sp_ = wide_stack() ? next : static_cast<std::uint16_t>((sp_ & 0xFF00) | (next & 0xFF));
    machine_.sm8500_write(stack_top(), value);
  }
  std::uint8_t pop() {
    const std::uint8_t value = machine_.sm8500_read(stack_top());
    const auto next = static_cast<std::uint16_t>(sp_ + 1);
    sp_ = wide_stack() ? next : static_cast<std::uint16_t>((sp_ & 0xFF00) | (next & 0xFF));
    return value;
  }
  [[nodiscard]] std::uint16_t stack_top() const { return wide_stack() ? sp_ : static_cast<std::uint16_t>(sp_ & 0xFF); }
  void push_pc() {
    push(static_cast<std::uint8_t>(pc_));
    push(static_cast<std::uint8_t>(pc_ >> 8));
  }
  void pop_pc() {
    const std::uint8_t high = pop();
    pc_ = static_cast<std::uint16_t>(high << 8 | pop());
  }

  // ---- flags ----
  void set_flags(unsigned changed, unsigned value) {
    ps1_ = static_cast<std::uint8_t>((ps1_ & ~changed) | (value & changed));
  }
  static unsigned zero_sign(unsigned value, unsigned bits) {
    const unsigned all = (1U << bits) - 1;
    return ((value & all) == 0 ? kZero : 0U) | ((value >> (bits - 1) & 1) != 0 ? kSign : 0U);
  }

  // The eight sums for a byte or a word; Compare gives back what it was given.
  std::uint16_t sum(unsigned kind, unsigned first, unsigned second, unsigned bits) {
    const unsigned top = 1U << (bits - 1);
    const unsigned all = (top << 1) - 1;
    if (kind >= kAnd) {
      const unsigned result = kind == kAnd ? first & second : kind == kOr ? first | second : first ^ second;
      // A word's sign is left alone.
      set_flags(kZero | kOverflow | (bits == 8 ? kSign : 0U), zero_sign(result, bits));
      return static_cast<std::uint16_t>(result);
    }
    const bool minus = kind != kAdd && kind != kAdc;
    const unsigned carry = (kind == kAdc || kind == kSbc) && (ps1_ & kCarry) != 0 ? 1U : 0U;
    const unsigned result = minus ? first - second - carry : first + second + carry;
    const unsigned other = minus ? second : ~second;
    unsigned flags = zero_sign(result, bits);
    flags |= (result & ~all) != 0 ? kCarry : 0U;
    flags |= ((first ^ other) & (first ^ result) & top) != 0 ? kOverflow : 0U;
    if (kind == kCmp) {
      set_flags(kCarry | kZero | kSign | kOverflow, flags);
      return static_cast<std::uint16_t>(first);
    }
    flags |= ((first ^ second ^ result) & 0x10) != 0 ? kHalf : 0U;
    flags |= minus ? kDecimal : 0U;
    set_flags(kCarry | kZero | kSign | kOverflow | kHalf | kDecimal, flags);
    return static_cast<std::uint16_t>(result & all);
  }

  std::uint8_t adjust(std::uint8_t value) {
    const bool half = (ps1_ & kHalf) != 0;
    bool carry = (ps1_ & kCarry) != 0;
    unsigned result = value;
    if ((ps1_ & kDecimal) != 0) {
      result -= (half ? 0x06U : 0U) + (carry ? 0x60U : 0U);
    } else {
      constexpr unsigned kMost = 0x99;
      carry = carry || value > kMost;
      result += (half || (value & 15) > 9 ? 0x06U : 0U) + (carry ? 0x60U : 0U);
    }
    set_flags(kCarry | kZero | kSign, zero_sign(result, 8) | (carry ? kCarry : 0U));
    return static_cast<std::uint8_t>(result);
  }

  // The first fourteen of the sixteen on one byte: CLR NEG COM RR RL RRC RLC SRL INC DEC SRA SLL DA SWAP.
  std::uint8_t unary(unsigned kind, std::uint8_t value) {
    constexpr unsigned kShifts = kCarry | kZero | kSign | kOverflow;
    const unsigned old_carry = (ps1_ & kCarry) != 0 ? 1U : 0U;
    unsigned result = value;
    unsigned out = 0;
    switch (kind) {
    case 0:
      return 0;
    case 1:
      result = (0U - value) & 0xFF;
      set_flags(kShifts, zero_sign(result, 8) | (result == 0 ? kCarry : 0U) | (result == 0x80 ? kOverflow : 0U));
      return static_cast<std::uint8_t>(result);
    case 2:
      result = ~value & 0xFFU;
      set_flags(kZero | kSign | kOverflow, zero_sign(result, 8));
      return static_cast<std::uint8_t>(result);
    case 3:
    case 5: // to the right, round or through the carry
      out = value & 1U;
      result = value >> 1U | (kind == 3 ? out : old_carry) << 7;
      set_flags(kShifts,
                zero_sign(result, 8) | (out != 0 ? kCarry : 0U) | ((value & ~result & 0x80) != 0 ? kOverflow : 0U));
      return static_cast<std::uint8_t>(result);
    case 4:
    case 6:
      out = value >> 7U;
      result = (value << 1U | (kind == 4 ? out : old_carry)) & 0xFF;
      set_flags(kShifts,
                zero_sign(result, 8) | (out != 0 ? kCarry : 0U) | (((value ^ result) & 0x80) != 0 ? kOverflow : 0U));
      return static_cast<std::uint8_t>(result);
    case 7:
    case 10:
      result = value >> 1U | (kind == 10 ? value & 0x80U : 0U);
      set_flags(kShifts, zero_sign(result, 8) | ((value & 1) != 0 ? kCarry : 0U));
      return static_cast<std::uint8_t>(result);
    case 8:
      result = (value + 1U) & 0xFF;
      set_flags(kZero | kSign | kOverflow, zero_sign(result, 8) | (result == 0x80 ? kOverflow : 0U));
      return static_cast<std::uint8_t>(result);
    case 9:
      result = (value - 1U) & 0xFF;
      set_flags(kZero | kSign | kOverflow, zero_sign(result, 8) | (result == 0x7F ? kOverflow : 0U));
      return static_cast<std::uint8_t>(result);
    case 11:
      result = value << 1U & 0xFF;
      set_flags(kShifts, zero_sign(result, 8) | ((value & 0x80) != 0 ? kCarry : 0U));
      return static_cast<std::uint8_t>(result);
    case 12:
      return adjust(value);
    default:
      return static_cast<std::uint8_t>(value << 4 | value >> 4);
    }
  }

  [[nodiscard]] bool condition(unsigned code) const {
    const bool carry = (ps1_ & kCarry) != 0, zero = (ps1_ & kZero) != 0;
    const bool less = ((ps1_ & kSign) != 0) != ((ps1_ & kOverflow) != 0);
    bool holds = false;
    switch (code & 7) {
    case 1:
      holds = less;
      break;
    case 2:
      holds = less || zero;
      break;
    case 3:
      holds = zero || carry;
      break;
    case 4:
      holds = (ps1_ & kOverflow) != 0;
      break;
    case 5:
      holds = (ps1_ & kSign) != 0;
      break;
    case 6:
      holds = zero;
      break;
    case 7:
      holds = carry;
      break;
    default: // never, and with the fourth bit always
      break;
    }
    return holds != ((code & 8) != 0);
  }

  int branch(bool taken, int cycles, int cycles_past) {
    const auto distance = static_cast<std::int8_t>(fetch());
    if (taken) {
      pc_ = static_cast<std::uint16_t>(pc_ + distance);
    }
    return taken ? cycles : cycles_past;
  }

  int illegal() { return kIllegalCycles + interrupt(kIllegal); }

  // ---- 00h to 0Fh ----
  int unary_file(unsigned kind) {
    constexpr unsigned kPush = 14;
    const std::uint8_t index = fetch();
    if (kind == kPush) {
      push(file(index));
      return wide_stack() ? 12 : 10;
    }
    if (kind > kPush) {
      set_file(index, pop());
      return wide_stack() ? 9 : 8;
    }
    set_file(index, unary(kind, file(index)));
    return kind == 1 ? 5 : kind == 13 ? 7 : 4;
  }

  // ---- 10h to 1Fh ----
  int group_10(std::uint8_t op) {
    if (op < 0x18) {
      const std::uint8_t both = fetch();
      const std::uint8_t target = both >> 3 & 7;
      if ((both & 0xC0) != 0) { // nobody knows
        return 5;
      }
      const std::uint8_t first = file(target);
      const std::uint16_t result = sum(op & 7, first, file(both & 7), 8);
      if ((op & 7) != kCmp) {
        set_file(target, static_cast<std::uint8_t>(result));
      }
      return 5;
    }
    switch (op) {
    case 0x18:
    case 0x19: { // INCW, DECW
      const std::uint8_t index = fetch();
      const bool up = op == 0x18;
      const auto result = static_cast<std::uint16_t>(file_word(index) + (up ? 1 : -1));
      set_flags(kZero | kSign | kOverflow, zero_sign(result, 16) | (result == (up ? 0x8000 : 0x7FFF) ? kOverflow : 0U));
      set_file_word(index, result);
      return 8;
    }
    case 0x1A:
    case 0x1B:
      return unary_memory(static_cast<unsigned>(op & 1) << 3);
    case 0x1C:
    case 0x1D: {
      const std::uint8_t which = fetch();
      const std::uint16_t address = bit_address(which);
      const std::uint8_t old = machine_.sm8500_read(address);
      machine_.sm8500_write(address,
                            static_cast<std::uint8_t>(op == 0x1D ? old | bit_of(which) : old & ~bit_of(which)));
      return (which & 0x38) != 0 ? 8 : 12;
    }
    case 0x1E: {
      const std::uint16_t value = file_word(fetch());
      push(static_cast<std::uint8_t>(value));
      push(static_cast<std::uint8_t>(value >> 8));
      return wide_stack() ? 12 : 9;
    }
    default: {
      const std::uint8_t index = fetch();
      set_file(index, pop());
      set_file(static_cast<std::uint8_t>(index + 1), pop());
      return wide_stack() ? 12 : 13;
    }
    }
  }

  int unary_memory(unsigned kind) {
    constexpr std::array<std::uint8_t, 14> kCycles = {7, 8, 7, 7, 7, 7, 7, 6, 7, 7, 6, 6, 7, 9};
    const std::uint8_t which = fetch();
    const std::uint16_t address = file(which >> 3 & 7);
    kind |= which & 7U;
    if (kind == 14) {
      push(machine_.sm8500_read(address));
      return wide_stack() ? 13 : 8;
    }
    if (kind == 15) {
      machine_.sm8500_write(address, pop());
      return wide_stack() ? 12 : 11;
    }
    machine_.sm8500_write(address, unary(kind, machine_.sm8500_read(address)));
    return kCycles[kind];
  }

  // A byte near a register, or one of the last page.
  std::uint16_t bit_address(std::uint8_t which) {
    const std::uint8_t offset = fetch();
    const std::uint8_t index = which >> 3 & 7;
    return static_cast<std::uint16_t>(index != 0 ? (offset + file(index)) & 0xFF : 0xFF00 | offset);
  }

  // ---- 20h to 3Fh ----
  // An address by one register, which stays in the first 256 bytes.
  std::uint16_t near_address(std::uint8_t which) {
    const std::uint8_t index = which & 7;
    const std::uint8_t value = file(index);
    switch (which >> 6) {
    case 0:
      return value;
    case 1:
      set_file(index, static_cast<std::uint8_t>(value + 1));
      return value;
    case 2: {
      const std::uint8_t offset = fetch();
      return index != 0 ? static_cast<std::uint8_t>(offset + value) : offset;
    }
    default:
      set_file(index, static_cast<std::uint8_t>(value - 1));
      return static_cast<std::uint8_t>(value - 1);
    }
  }
  std::uint16_t far_address(std::uint8_t which, unsigned step) {
    const std::uint8_t index = kPairs[which & 7U];
    const std::uint16_t value = file_word(index);
    switch (which >> 6) {
    case 0:
      return value;
    case 1:
      set_file_word(index, static_cast<std::uint16_t>(value + step));
      return value;
    case 2: {
      const std::uint16_t offset = fetch_word();
      return static_cast<std::uint16_t>(index != 0 ? offset + value : offset);
    }
    default:
      set_file_word(index, static_cast<std::uint16_t>(value - step));
      return static_cast<std::uint16_t>(value - step);
    }
  }
  static int address_cycles(std::uint8_t which, const std::array<std::uint8_t, 5>& cycles) {
    const unsigned kind = which >> 6U;
    return cycles[kind == 2 && (which & 7) != 0 ? 4 : kind]; // the last is the one with an index
  }

  int memory_sum(unsigned kind, std::uint8_t which, std::uint16_t address) {
    const std::uint8_t target = which >> 3 & 7;
    if (kind == kMove) {
      set_file(target, machine_.sm8500_read(address));
      return 0;
    }
    const std::uint8_t first = file(target);
    const std::uint16_t result = sum(kind, first, machine_.sm8500_read(address), 8);
    if (kind != kCmp) {
      set_file(target, static_cast<std::uint8_t>(result));
    }
    return 0;
  }

  int group_20(std::uint8_t op) {
    constexpr std::array<std::uint8_t, 5> kSums = {7, 8, 10, 9, 8}, kLoads = {6, 7, 10, 8, 7},
                                          kStores = {8, 8, 10, 9, 9};
    if (op <= 0x28) {
      const std::uint8_t which = fetch();
      const unsigned kind = op & 15U;
      memory_sum(kind, which, near_address(which));
      return address_cycles(which, kind == kMove ? kLoads : kSums);
    }
    switch (op) {
    case 0x29: {
      const std::uint8_t which = fetch();
      const std::uint16_t address = near_address(which);
      machine_.sm8500_write(address, file(which >> 3 & 7));
      return address_cycles(which, kStores);
    }
    case 0x2A:
    case 0x2B: { // BBC and BBS in the memory
      const std::uint8_t which = fetch();
      const bool set = (machine_.sm8500_read(bit_address(which)) & bit_of(which)) != 0;
      return branch(set == (op == 0x2B), 14, 10) + ((which & 0x38) == 0 ? 2 : 0);
    }
    case 0x2C: {
      const std::uint8_t index = fetch();
      const std::uint8_t low = file(static_cast<std::uint8_t>(index + 1));
      set_file(index, (low & 0x80) != 0 ? 0xFF : 0);
      return 6;
    }
    case 0x2E:
      ps0_ = fetch();
      return 4;
    case 0x2F: {
      const std::uint8_t index = fetch();
      const unsigned left = file(index) & fetch();
      set_flags(kZero | kOverflow, left == 0 ? kZero : 0U);
      return 6;
    }
    default:
      return illegal();
    }
  }

  int group_30(std::uint8_t op) {
    constexpr std::array<std::uint8_t, 5> kBytes = {8, 13, 11, 13, 15}, kWords = {11, 16, 14, 16, 18};
    if (op <= 0x3B) {
      const std::uint8_t which = fetch();
      const unsigned kind = op & 15U;
      if (kind <= kMove) {
        memory_sum(kind, which, far_address(which, 1));
        return address_cycles(which, kBytes);
      }
      if (op == 0x39) {
        const std::uint16_t address = far_address(which, 1);
        machine_.sm8500_write(address, file(which >> 3 & 7));
        return address_cycles(which, kBytes);
      }
      const std::uint16_t address = far_address(which, 2);
      const std::uint8_t index = kPairs[which >> 3 & 7U];
      if (op == 0x3A) {
        set_file_word(index, read_word(address));
      } else {
        write_word(address, file_word(index));
      }
      return address_cycles(which, kWords);
    }
    switch (op) {
    case 0x3C: {
      const std::uint8_t both = fetch();
      if ((both & 0xC0) == 0) {
        set_file_word(kPairs[both >> 3 & 7U], file_word(kPairs[both & 7U]));
      }
      return 7;
    }
    case 0x3E:
    case 0x3F: { // JMP and CALL to an address in a register or in the memory
      const std::uint8_t which = fetch();
      const bool call = op == 0x3F;
      std::uint16_t target = 0;
      int cycles = 0;
      if (which >> 6 == 0) {
        target = file_word(kPairs[which & 7U]);
        cycles = !call ? 7 : wide_stack() ? 14 : 11;
      } else if (which >> 6 == 1) {
        const std::uint8_t index = which >> 3 & 7;
        const std::uint16_t table = fetch_word();
        target = read_word(static_cast<std::uint16_t>(table + (index != 0 ? file(index) : 0)));
        cycles = (!call ? 15 : wide_stack() ? 22 : 19) + (index != 0 ? 4 : 0);
      } else {
        return illegal();
      }
      if (call) {
        push_pc();
      }
      pc_ = target;
      return cycles;
    }
    default:
      return illegal();
    }
  }

  // ---- 40h to 5Fh ----
  int file_sum(unsigned kind, std::uint8_t index, std::uint8_t second) {
    if (kind == kMove) {
      set_file(index, second);
    } else {
      const std::uint16_t result = sum(kind, file(index), second, 8);
      if (kind != kCmp) {
        set_file(index, static_cast<std::uint8_t>(result));
      }
    }
    return 6;
  }
  int multiply(std::uint8_t second, std::uint8_t index) {
    const auto result = static_cast<std::uint16_t>(file(index | 1) * second);
    set_file_word(index, result);
    set_flags(kZero | kOverflow, result == 0 ? kZero : 0U);
    return 24;
  }

  int group_40(std::uint8_t op) {
    if (op <= 0x48) {
      const std::uint8_t source = fetch();
      const std::uint8_t second = file(source);
      return file_sum(op & 15U, fetch(), second);
    }
    switch (op) {
    case 0x49: {
      const std::uint16_t target = fetch_word();
      push_pc();
      pc_ = target;
      return wide_stack() ? 12 : 10;
    }
    case 0x4A: {
      const std::uint16_t value = file_word(fetch());
      set_file_word(fetch(), value);
      return 8;
    }
    case 0x4B: {
      const std::uint8_t index = fetch();
      set_file_word(index, fetch_word());
      return 9;
    }
    case 0x4C: {
      const std::uint8_t second = file(fetch());
      return multiply(second, fetch());
    }
    case 0x4D: {
      const std::uint8_t second = fetch();
      return multiply(second, fetch());
    }
    case 0x4E:
      return move_bit();
    default:
      return combine_bit();
    }
  }
  int move_bit() {
    const std::uint8_t which = fetch();
    const std::uint8_t index = fetch();
    const std::uint8_t value = file(index);
    const std::uint8_t bit = bit_of(which);
    if (which >> 6 == 1) {
      set_file(index, static_cast<std::uint8_t>((ps1_ & kBit) != 0 ? value | bit : value & ~bit));
    } else if (which >> 6 == 0) {
      set_flags(kZero | kOverflow | kBit, (value & bit) != 0 ? kBit : kZero);
    }
    return 6;
  }
  int combine_bit() {
    const std::uint8_t which = fetch();
    const bool other = (file(fetch()) & bit_of(which)) != 0;
    const bool held = (ps1_ & kBit) != 0;
    if (which >> 6 == 0) { // BCMP
      set_flags(kZero | kOverflow, held == other ? kZero : 0U);
      return 6;
    }
    const bool result = which >> 6 == 1 ? held && other : which >> 6 == 2 ? held || other : held != other;
    set_flags(kZero | kOverflow | kBit, result ? kBit : kZero);
    return 6;
  }

  int divide(std::uint8_t index, unsigned second, std::uint8_t* remainder) {
    if (second == 0) {
      set_flags(kZero | kOverflow, kOverflow);
      return 0;
    }
    const unsigned first = file_word(index);
    if (remainder != nullptr) {
      *remainder = static_cast<std::uint8_t>(first % second);
    }
    set_file_word(index, static_cast<std::uint16_t>(first / second));
    set_flags(kZero | kOverflow, first / second == 0 ? kZero : 0U);
    return 0;
  }

  int group_50(std::uint8_t op) {
    if (op <= 0x58) {
      const std::uint8_t second = fetch();
      return file_sum(op & 15U, fetch(), second);
    }
    switch (op) {
    case 0x5A:
    case 0x5B: { // CMP and MOV of a constant with a byte by a register
      constexpr std::array<std::uint8_t, 5> kCompares = {7, 8, 11, 8, 11}, kMoves = {6, 7, 10, 7, 10};
      const std::uint8_t which = fetch();
      const std::uint16_t address = near_address(which);
      const std::uint8_t value = fetch();
      if (op == 0x5A) {
        sum(kCmp, machine_.sm8500_read(address), value, 8);
        return address_cycles(which, kCompares);
      }
      machine_.sm8500_write(address, value);
      return address_cycles(which, kMoves);
    }
    case 0x5C: {
      const std::uint8_t source = fetch();
      const std::uint8_t index = fetch();
      const std::uint8_t second = file(static_cast<std::uint8_t>(source + 1));
      std::uint8_t remainder = 0;
      divide(index, second, &remainder);
      if (second != 0) {
        set_file(source, remainder);
      }
      return 47;
    }
    case 0x5D: {
      const std::uint8_t second = fetch();
      divide(fetch(), second, nullptr);
      return 44;
    }
    case 0x5E: {
      const std::uint8_t index = fetch();
      const std::uint8_t mask = fetch();
      const std::uint8_t second = file(fetch());
      set_file(index, static_cast<std::uint8_t>((file(index) & mask) | second));
      return 9;
    }
    case 0x5F: {
      const std::uint8_t index = fetch();
      const std::uint8_t mask = fetch();
      const std::uint8_t second = fetch();
      set_file(index, static_cast<std::uint8_t>((file(index) & mask) | second));
      return 8;
    }
    default:
      return illegal();
    }
  }

  // ---- 60h to 7Fh ----
  int wide_sum(std::uint8_t op) {
    const unsigned kind = op & 7U;
    std::uint8_t index = 0;
    std::uint16_t second = 0;
    if ((op & 8) == 0) {
      second = file_word(fetch());
      index = fetch();
    } else {
      index = fetch();
      second = fetch_word();
    }
    const std::uint16_t result = sum(kind, file_word(index), second, 16);
    if (kind == kCmp) {
      return 9;
    }
    set_file_word(index, result);
    return kind < kAnd ? 10 : (op & 8) == 0 ? 14 : 13;
  }
  int group_70(std::uint8_t op) {
    if (op >= 0x78) {
      set_file_word(kPairs[op & 7U], fetch_word());
      return 6;
    }
    const auto left = static_cast<std::uint8_t>(file(op & 7) - 1);
    set_file(op & 7, left);
    return branch(left != 0, 10, 6);
  }

  // ---- F0h to FFh ----
  int control(std::uint8_t op) {
    switch (op) {
    case 0xF0:
      machine_.sm8500_stop();
      return 2;
    case 0xF1:
      halted_ = true;
      return 2;
    case 0xF8:
      pop_pc();
      return wide_stack() ? 10 : 8;
    case 0xF9:
      ps1_ = pop();
      pop_pc();
      return wide_stack() ? 12 : 10;
    case 0xFA:
      set_flags(kCarry, 0);
      return 2;
    case 0xFB:
      ps1_ ^= kCarry;
      return 2;
    case 0xFC:
      set_flags(kCarry, kCarry);
      return 2;
    case 0xFD:
      set_flags(kEnable, kEnable);
      return 2;
    case 0xFE:
      set_flags(kEnable, 0);
      return 2;
    case 0xFF:
      return 2;
    default:
      return illegal();
    }
  }

  Machine& machine_;
  std::uint16_t pc_ = kStart;
  std::uint16_t sp_ = 0;
  std::uint8_t ps0_ = 0;
  std::uint8_t ps1_ = 0;
  std::uint8_t sys_ = 0;
  bool halted_ = false;
};

} // namespace vitrine::devices
