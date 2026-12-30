// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: libevmu @ d6f31e4ebc lib/source/hw/evmu_cpu.c, evmu_isa.c, evmu_pic.c (the order of an instruction's
// cycles, the sampling of interrupts), Copyright (c) 2023 Falco Girgis, MIT

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Sanyo's LC86000 series, eight bits: programs come from one address space of 64K, and data from another of 512
// places. Its first half is RAM, in two banks; the second half has the registers, the processor's own first.
//
// `Machine` has:
//   std::uint8_t lc86k_fetch(std::uint16_t address);                 // the program
//   std::uint8_t lc86k_table(std::uint16_t address);                 // LDC, constants beside the program
//   std::uint8_t lc86k_flash_read(std::uint16_t address);            // LDF
//   void lc86k_flash_write(std::uint16_t address, std::uint8_t value); // STF
//   std::uint8_t lc86k_read(std::uint16_t address);                  // the chip's registers, 10Ah to 1FFh
//   std::uint8_t lc86k_look(std::uint16_t address) const;            // the same, with nothing happening
//   std::uint8_t lc86k_latch(std::uint16_t address) const;           // what a change of a register starts from
//   void lc86k_write(std::uint16_t address, std::uint8_t value);
//   bool lc86k_test_and_clear(std::uint16_t address, std::uint8_t mask); // BPC; true if a bit was set
//   Lc86kSample lc86k_sample(std::uint16_t address, bool branch) const;  // when a load or a bit's branch looks
//   void lc86k_cycle();                                              // a machine cycle goes by
//   void lc86k_far_jump(std::uint16_t from);                         // the JMPF that stood there is through
//   std::uint16_t lc86k_requests() const;                            // bit n for the vector at 8n+3
enum class Lc86kSample : std::uint8_t { Late, BeforeLastCycle, First };

template <typename Machine>
class Lc86k {
public:
  // The flags of PSW. Parity follows the accumulator.
  static constexpr unsigned kCarry = 0x80, kHalf = 0x40, kIndirectBank = 0x18, kOverflow = 0x04, kRamBank = 0x02,
                            kParity = 0x01;
  static constexpr std::size_t kRamSize = 512;

  explicit Lc86k(Machine& machine) : machine_(machine) {}

  void power_on() {
    ram_.fill(0);
    reset();
  }
  void reset() {
    constexpr std::uint8_t kStackStart = 0x7F;
    a_ = b_ = c_ = 0;
    psw_ = 0;
    table_ = 0;
    sp_ = kStackStart;
    enable_ = priority_ = 0;
    halted_ = held_ = false;
    levels_.fill(false);
    accepts_ = true;
    pc_ = 0;
  }

  [[nodiscard]] std::uint16_t pc() const { return pc_; }
  void set_pc(std::uint16_t pc) { pc_ = pc; }
  [[nodiscard]] std::uint8_t sp() const { return sp_; }
  [[nodiscard]] std::uint8_t psw() const { return psw_; }
  [[nodiscard]] std::uint16_t table_pointer() const { return table_; }
  [[nodiscard]] std::span<std::uint8_t, kRamSize> ram() { return ram_; }
  [[nodiscard]] bool held() const { return held_; }
  void wake() { held_ = false; }
  // True once, when the instruction before was an interrupt's entry.
  bool take_entered() {
    const bool entered = entered_;
    entered_ = false;
    return entered;
  }

  // A place of the data's space as the program would read it, with nothing happening.
  [[nodiscard]] std::uint8_t look(std::uint16_t address) const {
    if (address < kRegisters) {
      return ram_[bank() | address];
    }
    switch (address) {
    case kA:
      return a_;
    case kPsw:
      return psw_;
    case kB:
      return b_;
    case kC:
      return c_;
    case kTableLow:
      return static_cast<std::uint8_t>(table_ & 0xFF);
    case kTableHigh:
      return static_cast<std::uint8_t>(table_ >> 8);
    case kSp:
      return sp_;
    case kPower:
      return static_cast<std::uint8_t>(0xFC | (held_ ? kHold : 0) | (halted_ ? kHalt : 0));
    case kEnable:
      return enable_;
    case kPriority:
      return priority_;
    default:
      return machine_.lc86k_look(address);
    }
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (address < kRegisters) {
      ram_[bank() | address] = value;
      return;
    }
    switch (address) {
    case kA:
      set_a(value);
      break;
    case kPsw:
      psw_ = static_cast<std::uint8_t>((value & ~kParity) | (psw_ & kParity));
      break;
    case kB:
      b_ = value;
      break;
    case kC:
      c_ = value;
      break;
    case kTableLow:
      table_ = static_cast<std::uint16_t>((table_ & 0xFF00) | value);
      break;
    case kTableHigh:
      table_ = static_cast<std::uint16_t>((table_ & 0x00FF) | value << 8);
      break;
    case kSp:
      sp_ = value;
      break;
    case kPower: // these three keep an interrupt out for one instruction
      held_ = (value & kHold) != 0;
      halted_ = (value & kHalt) != 0;
      accepts_ = false;
      break;
    case kEnable:
      enable_ = value;
      accepts_ = false;
      break;
    case kPriority:
      priority_ = value;
      accepts_ = false;
      break;
    default:
      machine_.lc86k_write(address, value);
      break;
    }
  }

  // One instruction with the interrupt after it, or a cycle of waiting. Not to be called while held.
  void step() {
    Request request;
    if (halted_) {
      request = choose();
      machine_.lc86k_cycle();
    } else {
      op_ = machine_.lc86k_fetch(pc_);
      first_ = machine_.lc86k_fetch(static_cast<std::uint16_t>(pc_ + 1U));
      second_ = machine_.lc86k_fetch(static_cast<std::uint16_t>(pc_ + 2U));
      const Shape shape = kShapes[op_];
      const Lc86kSample when = when_sampled();
      sampled_ = when != Lc86kSample::Late;
      if (when == Lc86kSample::First) {
        sample_ = look(early_place());
      }
      for (int cycle = 1; cycle < shape.cycles; ++cycle) {
        machine_.lc86k_cycle();
      }
      if (when == Lc86kSample::BeforeLastCycle) {
        sample_ = look(early_place());
      }
      request = choose(); // an instruction can still take back a request that is already chosen
      machine_.lc86k_cycle();
      pc_ = static_cast<std::uint16_t>(pc_ + shape.length);
      if ((op_ & 8) != 0) {
        execute_bit();
      } else {
        execute();
      }
    }
    serve(request);
  }

  // For programs and tests: how an instruction is made.
  [[nodiscard]] static int length(std::uint8_t op) { return kShapes[op].length; }
  [[nodiscard]] static int cycles(std::uint8_t op) { return kShapes[op].cycles; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("lc86k", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("a", a_);
      archive.sync("psw", psw_);
      archive.sync("b", b_);
      archive.sync("c", c_);
      archive.sync("table", table_);
      archive.sync("sp", sp_);
      archive.sync("enable", enable_);
      archive.sync("priority", priority_);
      archive.sync("pc", pc_);
      archive.sync("halted", halted_);
      archive.sync("held", held_);
      archive.sync("accepts", accepts_);
      archive.sync("entered", entered_);
      for (bool& level : levels_) {
        archive.sync("level", level);
      }
    });
  }

private:
  struct Shape {
    std::uint8_t length;
    std::uint8_t cycles;
  };
  struct Request {
    int vector = -1;
    std::size_t level = 0;
  };
  static constexpr std::uint16_t kRegisters = 0x100;
  static constexpr std::uint16_t kA = 0x100, kPsw = 0x101, kB = 0x102, kC = 0x103, kTableLow = 0x104,
                                 kTableHigh = 0x105, kSp = 0x106, kPower = 0x107, kEnable = 0x108, kPriority = 0x109,
                                 kChip = 0x10A;
  static constexpr std::uint8_t kHalt = 1, kHold = 2;
  static constexpr std::size_t kLow = 0, kHigh = 1, kHighest = 2;

  static constexpr std::array<Shape, 256> kShapes = [] {
    std::array<Shape, 256> shapes{};
    for (std::size_t op = 0; op < shapes.size(); ++op) {
      const std::size_t row = op >> 4, column = op & 15;
      Shape& shape = shapes[op];
      if (column >= 8) { // calls and jumps within 4K, branches on a bit, changes of one
        const std::size_t kind = op & 0xE8;
        const bool jump = kind == 0x08 || kind == 0x28;
        const bool branch = kind == 0x48 || kind == 0x68 || kind == 0x88;
        shape = jump ? Shape{2, 2} : (branch ? Shape{3, 2} : Shape{2, 1});
      } else if (column >= 4) { // a place by a pointer
        shape = row == 2 ? Shape{2, 1} : (row == 3 || row == 4 ? Shape{3, 2} : (row == 5 ? Shape{2, 2} : Shape{1, 1}));
      } else if (column >= 2) { // a place
        shape = row >= 2 && row <= 5 ? Shape{3, 2} : Shape{2, 1};
      } else {
        shape = {2, 1}; // with a constant
      }
    }
    shapes[0x00] = shapes[0xC0] = shapes[0xD0] = shapes[0xE0] = shapes[0xF0] = {1, 1};
    shapes[0x01] = shapes[0x80] = shapes[0x90] = {2, 2};
    shapes[0x10] = shapes[0x11] = {3, 4};
    shapes[0x20] = shapes[0x21] = shapes[0x31] = shapes[0x41] = {3, 2};
    shapes[0x30] = shapes[0x40] = {1, 7};
    shapes[0x50] = shapes[0x51] = shapes[0xA0] = shapes[0xB0] = shapes[0xC1] = {1, 2};
    shapes[0x60] = shapes[0x61] = shapes[0x70] = shapes[0x71] = {2, 2};
    return shapes;
  }();

  // ---- memory ----
  [[nodiscard]] std::size_t bank() const { return (psw_ & kRamBank) != 0 ? kRamSize / 2 : 0; }
  std::uint8_t read(std::uint16_t address) { return address < kChip ? look(address) : machine_.lc86k_read(address); }
  [[nodiscard]] std::uint8_t latch(std::uint16_t address) const {
    return address < kChip ? look(address) : machine_.lc86k_latch(address);
  }
  void set_a(std::uint8_t value) {
    a_ = value;
    psw_ = static_cast<std::uint8_t>((psw_ & ~kParity) | (std::popcount(value) & 1));
  }
  void set_flags(unsigned mask, unsigned value) { psw_ = static_cast<std::uint8_t>((psw_ & ~mask) | value); }
  // The stack is always in the first bank.
  void push(std::uint8_t value) { ram_[++sp_] = value; }
  std::uint8_t pop() { return ram_[sp_--]; }
  void push_pc() {
    push(static_cast<std::uint8_t>(pc_ & 0xFF));
    push(static_cast<std::uint8_t>(pc_ >> 8));
  }
  void pop_pc() {
    const unsigned high = pop();
    pc_ = static_cast<std::uint16_t>(high << 8 | pop());
  }

  // ---- places ----
  [[nodiscard]] std::uint16_t direct() const { return static_cast<std::uint16_t>((op_ & 1) << 8 | first_); }
  [[nodiscard]] std::uint16_t bit_place() const { return static_cast<std::uint16_t>((op_ & 0x10) << 4 | first_); }
  // By a pointer in one of the first sixteen bytes; the last two of four pointers are to registers.
  [[nodiscard]] std::uint16_t indirect() const {
    const auto pointer = static_cast<std::size_t>((op_ & 3) | (psw_ & kIndirectBank) >> 1);
    return static_cast<std::uint16_t>((op_ & 2) << 7 | ram_[bank() | pointer]);
  }
  [[nodiscard]] bool by_pointer() const { return (op_ & 4) != 0; }
  [[nodiscard]] std::uint16_t place() const { return by_pointer() ? indirect() : direct(); }
  void branch(bool taken, std::uint8_t offset) {
    if (taken) {
      pc_ = static_cast<std::uint16_t>(pc_ + (offset ^ 0x80U) - 0x80U);
    }
  }

  // ---- loads and branches that look at a register before the instruction's end ----
  [[nodiscard]] bool is_load() const { return op_ == 0x02 || op_ == 0x03; }
  [[nodiscard]] bool is_bit_branch() const { return (op_ & 0xE8) == 0x68 || (op_ & 0xE8) == 0x88; }
  [[nodiscard]] std::uint16_t early_place() const { return is_load() ? direct() : bit_place(); }
  [[nodiscard]] Lc86kSample when_sampled() const {
    if ((!is_load() && !is_bit_branch()) || early_place() < kChip) {
      return Lc86kSample::Late;
    }
    return machine_.lc86k_sample(early_place(), is_bit_branch());
  }
  std::uint8_t read_sampled(std::uint16_t address) { return sampled_ ? sample_ : read(address); }

  // ---- instructions ----
  void execute_bit() {
    const std::uint16_t address = bit_place();
    const auto mask = static_cast<std::uint8_t>(1U << (op_ & 7));
    switch (op_ & 0xE8) {
    case 0x08: // CALL
      push_pc();
      jump_near();
      break;
    case 0x28: // JMP
      jump_near();
      break;
    case 0x48: // BPC
      if (address < kChip) {
        const std::uint8_t value = look(address);
        if ((value & mask) != 0) {
          write(address, static_cast<std::uint8_t>(value & ~mask));
          branch(true, second_);
        }
      } else {
        branch(machine_.lc86k_test_and_clear(address, mask), second_);
      }
      break;
    case 0x68: // BP
      branch((read_sampled(address) & mask) != 0, second_);
      break;
    case 0x88: // BN
      branch((read_sampled(address) & mask) == 0, second_);
      break;
    case 0xA8: // NOT1
      write(address, static_cast<std::uint8_t>(latch(address) ^ mask));
      break;
    case 0xC8: // CLR1
      write(address, static_cast<std::uint8_t>(latch(address) & ~mask));
      break;
    default: // SET1
      write(address, static_cast<std::uint8_t>(latch(address) | mask));
      break;
    }
  }
  void jump_near() { pc_ = static_cast<std::uint16_t>((pc_ & 0xF000) | (op_ & 0x10) << 7 | (op_ & 7) << 8 | first_); }

  void execute() {
    if ((op_ & 6) == 0) {
      switch (op_) {
      case 0x31:
        compare(a_, first_, true);
        return;
      case 0x41:
        compare(a_, first_, false);
        return;
      case 0x81:
      case 0x91:
      case 0xA1:
      case 0xB1:
      case 0xD1:
      case 0xE1:
      case 0xF1:
        sum(first_);
        return;
      default:
        execute_plain();
        return;
      }
    }
    const std::uint16_t address = place();
    switch (op_ >> 4) {
    case 0x0: // LD
      set_a(read_sampled(address));
      break;
    case 0x1: // ST
      write(address, a_);
      break;
    case 0x2: // MOV
      write(address, by_pointer() ? first_ : second_);
      break;
    case 0x3: // BE: a pointer's place with a constant, or the accumulator with a place
    case 0x4: // BNE
      if (by_pointer()) {
        compare(read(address), first_, op_ < 0x40);
      } else {
        compare(a_, read(address), op_ < 0x40);
      }
      break;
    case 0x5: { // DBNZ
      const auto value = static_cast<std::uint8_t>(latch(address) - 1);
      write(address, value);
      branch(value != 0, by_pointer() ? first_ : second_);
      break;
    }
    case 0x6: // INC
      write(address, static_cast<std::uint8_t>(latch(address) + 1));
      break;
    case 0x7: // DEC
      write(address, static_cast<std::uint8_t>(latch(address) - 1));
      break;
    case 0xC: { // XCH
      const std::uint8_t value = look(address), old = a_;
      set_a(value);
      write(address, old);
      break;
    }
    default:
      sum(read(address));
      break;
    }
  }

  void execute_plain() {
    const auto word = static_cast<std::uint16_t>(first_ << 8 | second_);
    const auto offset = static_cast<std::uint16_t>((second_ << 8 | first_) - 1);
    switch (op_) {
    case 0x01: // BR
      branch(true, first_);
      break;
    case 0x10: // CALLR, from the instruction's last byte on
      push_pc();
      pc_ = static_cast<std::uint16_t>(pc_ + offset);
      break;
    case 0x11: // BRF
      pc_ = static_cast<std::uint16_t>(pc_ + offset);
      break;
    case 0x20: // CALLF
      push_pc();
      pc_ = word;
      break;
    case 0x21: // JMPF
      machine_.lc86k_far_jump(static_cast<std::uint16_t>(pc_ - kShapes[op_].length));
      pc_ = word;
      break;
    case 0x30: { // MUL: B, A and C are the product, from the top
      const unsigned product = (static_cast<unsigned>(a_) << 8 | c_) * b_;
      c_ = static_cast<std::uint8_t>(product & 0xFF);
      b_ = static_cast<std::uint8_t>(product >> 16);
      set_a(static_cast<std::uint8_t>(product >> 8 & 0xFF));
      set_flags(kCarry | kOverflow, product > 0xFFFF ? kOverflow : 0U);
      break;
    }
    case 0x40: { // DIV: A and C by B, which gets the rest
      const unsigned dividend = static_cast<unsigned>(a_) << 8 | c_, divisor = b_;
      const unsigned quotient = divisor == 0 ? 0xFFFFU : dividend / divisor;
      b_ = divisor == 0 ? c_ : static_cast<std::uint8_t>(dividend % divisor);
      c_ = static_cast<std::uint8_t>(quotient & 0xFF);
      set_a(static_cast<std::uint8_t>(quotient >> 8));
      set_flags(kCarry | kOverflow, divisor == 0 ? kOverflow : 0U);
      break;
    }
    case 0x50: // LDF
      set_a(machine_.lc86k_flash_read(table_));
      break;
    case 0x51: // STF
      machine_.lc86k_flash_write(table_, a_);
      break;
    case 0x60: // PUSH
    case 0x61:
      push(read(direct()));
      break;
    case 0x70: // POP
    case 0x71:
      write(direct(), pop());
      break;
    case 0x80: // BZ
      branch(a_ == 0, first_);
      break;
    case 0x90: // BNZ
      branch(a_ != 0, first_);
      break;
    case 0xA0: // RET
      pop_pc();
      break;
    case 0xB0: // RETI
      pop_pc();
      accepts_ = false;
      for (std::size_t level = levels_.size(); level-- > 0;) {
        if (levels_[level]) {
          levels_[level] = false;
          break;
        }
      }
      break;
    case 0xC0: // ROR
      set_a(std::rotr(a_, 1));
      break;
    case 0xC1: // LDC
      set_a(machine_.lc86k_table(static_cast<std::uint16_t>(table_ + a_)));
      break;
    case 0xD0: { // RORC
      const unsigned carry = psw_ & kCarry;
      set_flags(kCarry, (a_ & 1U) << 7);
      set_a(static_cast<std::uint8_t>(a_ >> 1 | carry));
      break;
    }
    case 0xE0: // ROL
      set_a(std::rotl(a_, 1));
      break;
    case 0xF0: { // ROLC
      const unsigned carry = psw_ >> 7;
      set_flags(kCarry, a_ & 0x80U);
      set_a(static_cast<std::uint8_t>(a_ << 1 | carry));
      break;
    }
    default: // NOP
      break;
    }
  }

  void compare(std::uint8_t left, std::uint8_t right, bool when_equal) {
    set_flags(kCarry, left < right ? kCarry : 0U);
    branch((left == right) == when_equal, second_);
  }
  void sum(std::uint8_t value) {
    switch (op_ >> 4) {
    case 0x8: // ADD
      add(value, 0);
      break;
    case 0x9: // ADDC
      add(value, psw_ >> 7);
      break;
    case 0xA: // SUB
      subtract(value, 0);
      break;
    case 0xB: // SUBC
      subtract(value, psw_ >> 7);
      break;
    case 0xD: // OR
      set_a(static_cast<std::uint8_t>(a_ | value));
      break;
    case 0xE: // AND
      set_a(static_cast<std::uint8_t>(a_ & value));
      break;
    default: // XOR
      set_a(static_cast<std::uint8_t>(a_ ^ value));
      break;
    }
  }
  void add(unsigned value, unsigned carry) {
    const unsigned result = a_ + value + carry;
    const unsigned flags = (result > 0xFF ? kCarry : 0U) | ((a_ & 15U) + (value & 15U) + carry > 15 ? kHalf : 0U) |
                           ((~(a_ ^ value) & (a_ ^ result) & 0x80U) != 0 ? kOverflow : 0U);
    set_flags(kCarry | kHalf | kOverflow, flags);
    set_a(static_cast<std::uint8_t>(result & 0xFF));
  }
  void subtract(unsigned value, unsigned borrow) {
    const unsigned result = a_ - value - borrow;
    const unsigned flags = (a_ < value + borrow ? kCarry : 0U) | ((a_ & 15U) < (value & 15U) + borrow ? kHalf : 0U) |
                           (((a_ ^ value) & (a_ ^ result) & 0x80U) != 0 ? kOverflow : 0U);
    set_flags(kCarry | kHalf | kOverflow, flags);
    set_a(static_cast<std::uint8_t>(result & 0xFF));
  }

  // ---- interrupts ----
  // The first of the requests that gets in over what is running, by its level.
  [[nodiscard]] Request choose() const {
    constexpr unsigned kMaster = 0x80, kFirstPair = 3;
    const unsigned requests = machine_.lc86k_requests();
    if (requests == 0) {
      return {};
    }
    // The first two answer to nothing, unless they are made ordinary ones of the low level.
    const unsigned ordinary = (enable_ & 1) != 0 ? 3U : enable_ & 2U;
    const unsigned high = static_cast<unsigned>(priority_) << 2;
    const bool enabled = (enable_ & kMaster) != 0;
    const std::array<unsigned, 3> masks = {enabled ? (~high & ~kFirstPair) | ordinary : 0U, enabled ? high : 0U,
                                           kFirstPair & ~ordinary};
    for (std::size_t level = kHighest + 1; level-- > kLow;) {
      if (levels_[level]) {
        break;
      }
      if (const unsigned mine = requests & masks[level]; mine != 0) {
        return {std::countr_zero(mine), level};
      }
    }
    return {};
  }
  void serve(Request request) {
    constexpr int kFirstVector = 0x03, kVectorSize = 8;
    if (!accepts_) {
      accepts_ = true;
      return;
    }
    while (request.vector >= 0) {
      levels_[request.level] = true;
      push_pc();
      halted_ = false;
      entered_ = true;
      pc_ = static_cast<std::uint16_t>(kFirstVector + request.vector * kVectorSize);
      machine_.lc86k_cycle();
      request = choose(); // a more urgent one comes in before the routine's first instruction
      machine_.lc86k_cycle();
    }
  }

  Machine& machine_;
  std::array<std::uint8_t, kRamSize> ram_{};
  std::uint8_t a_ = 0;
  std::uint8_t psw_ = 0;
  std::uint8_t b_ = 0;
  std::uint8_t c_ = 0;
  std::uint16_t table_ = 0;
  std::uint8_t sp_ = 0;
  std::uint8_t enable_ = 0;
  std::uint8_t priority_ = 0;
  std::uint16_t pc_ = 0;
  bool halted_ = false;
  bool held_ = false;
  bool accepts_ = true;
  bool entered_ = false;
  std::array<bool, 3> levels_{};

  // Of the instruction that runs.
  std::uint8_t op_ = 0;
  std::uint8_t first_ = 0;
  std::uint8_t second_ = 0;
  bool sampled_ = false;
  std::uint8_t sample_ = 0;
};

} // namespace vitrine::devices
