// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Peter Trauner
// Derived from: MAME @ db241df3f0 src/devices/cpu/lh5801/lh5801.cpp, 5801tbl.hxx (`lh5801_cpu_device`)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Sharp's LH5801 (README.md), the 8-bit CMOS processor of the PC-1500, templated on the machine's bus:
//
//   std::uint8_t read(std::uint16_t address, bool me1);            // ME0 is the memory, ME1 the second space
//   void write(std::uint16_t address, std::uint8_t value, bool me1);
//   std::uint8_t input();                                          // the IN0-IN7 pins, which ITA reads
//   void instruction_start(std::uint16_t pc);
//
// `step()` runs one instruction, or enters an interrupt, and returns the machine cycles it took (the crystal / 2).
// The 9-bit timer counts at the crystal / 128 and asks for its interrupt when it reaches 1FF.
template <class Link>
class Lh5801 final {
public:
  // The status register T.
  static constexpr std::uint8_t kCarry = 0x01;
  static constexpr std::uint8_t kInterruptEnable = 0x02;
  static constexpr std::uint8_t kZero = 0x04;
  static constexpr std::uint8_t kOverflow = 0x08;
  static constexpr std::uint8_t kHalfCarry = 0x10;

  static constexpr int kTimerCycles = 64; // machine cycles to a count of the timer

  explicit Lh5801(Link& link) : link_(link) {}

  void power_on() {
    reg_ = {};
    s_ = 0;
    a_ = 0;
    t_ = 0;
    total_cycles_ = 0;
    timer_ = 0;
    pu_ = pv_ = display_ = false;
    bf_ = true;
    reset();
  }
  void reset() {
    p_ = word_at(0xFFFE);
    halted_ = false;
    requests_ = {};
    divider_ = 0;
  }

  // The maskable interrupt and the non-maskable one: both take a rising edge.
  void set_mi(bool level) {
    if (level && !mi_) {
      requests_[2] = 1;
    }
    mi_ = level;
  }
  void set_nmi(bool level) {
    if (level && !nmi_) {
      requests_[0] = 1;
    }
    nmi_ = level;
  }

  [[nodiscard]] std::uint16_t pc() const { return p_; }
  [[nodiscard]] std::uint16_t sp() const { return s_; }
  void set_pc(std::uint16_t value) { p_ = value; }
  void set_sp(std::uint16_t value) { s_ = value; }
  void set_x(std::uint16_t value) { reg_[0] = value; }
  void set_y(std::uint16_t value) { reg_[1] = value; }
  void set_u(std::uint16_t value) { reg_[2] = value; }
  void set_a(std::uint8_t value) { a_ = value; }
  void set_t(std::uint8_t value) { t_ = value; }
  [[nodiscard]] std::uint8_t a() const { return a_; }
  [[nodiscard]] std::uint8_t t() const { return t_; }
  [[nodiscard]] std::uint16_t x() const { return reg_[0]; }
  [[nodiscard]] std::uint16_t y() const { return reg_[1]; }
  [[nodiscard]] std::uint16_t u() const { return reg_[2]; }
  [[nodiscard]] std::uint16_t timer() const { return timer_; }
  [[nodiscard]] bool pu() const { return pu_; }
  [[nodiscard]] bool pv() const { return pv_; }
  [[nodiscard]] bool display_on() const { return display_; } // the DISP flip-flop
  [[nodiscard]] bool bf() const { return bf_; }              // reset by OFF: the machine's power
  void set_bf() { bf_ = true; }
  [[nodiscard]] bool halted() const { return halted_; }
  [[nodiscard]] std::uint64_t total_cycles() const { return total_cycles_; }
  [[nodiscard]] bool opcode_fetch() const { return fetching_; }

  int step() {
    cycles_ = 0;
    if (halted_ && (requests_[0] != 0 || requests_[1] != 0 || requests_[2] != 0)) {
      halted_ = false; // any request ends HLT, taken or not
    }
    if (!take_interrupt()) {
      if (halted_) {
        cycles_ = 8;
      } else {
        link_.instruction_start(p_);
        instruction();
      }
    }
    run_timer(cycles_);
    total_cycles_ += static_cast<std::uint64_t>(cycles_);
    return cycles_;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("lh5801", 2, [&] {
      archive.sync_array("reg", std::span(reg_));
      archive.sync("p", p_);
      archive.sync("s", s_);
      archive.sync("a", a_);
      archive.sync("t", t_);
      archive.sync("timer", timer_);
      archive.sync("divider", divider_);
      archive.sync("pu", pu_);
      archive.sync("pv", pv_);
      archive.sync("display", display_);
      archive.sync("bf", bf_);
      archive.sync("halted", halted_);
      archive.sync("mi", mi_);
      archive.sync("nmi", nmi_);
      archive.sync_array("requests", std::span(requests_));
      if (archive.section_version() >= 2) {
        archive.sync("total_cycles", total_cycles_);
      }
    });
  }

private:
  enum : int { kX = 0, kY = 1, kU = 2 };

  // ---- the bus ----
  [[nodiscard]] std::uint8_t mem(std::uint16_t address, bool me1 = false) { return link_.read(address, me1); }
  void put(std::uint16_t address, std::uint8_t value, bool me1 = false) { link_.write(address, value, me1); }
  [[nodiscard]] std::uint16_t word_at(std::uint16_t address) {
    const std::uint8_t high = mem(address);
    return static_cast<std::uint16_t>(high << 8 | mem(static_cast<std::uint16_t>(address + 1)));
  }
  [[nodiscard]] std::uint8_t fetch() {
    fetching_ = true;
    const std::uint8_t value = mem(p_++);
    fetching_ = false;
    return value;
  }
  [[nodiscard]] std::uint16_t fetch_word() {
    const std::uint8_t high = fetch();
    return static_cast<std::uint16_t>(high << 8 | fetch());
  }

  // ---- the registers' halves ----
  [[nodiscard]] std::uint8_t low(int reg) const { return static_cast<std::uint8_t>(reg_[reg]); }
  [[nodiscard]] std::uint8_t high(int reg) const { return static_cast<std::uint8_t>(reg_[reg] >> 8); }
  void set_low(int reg, std::uint8_t value) { reg_[reg] = static_cast<std::uint16_t>((reg_[reg] & 0xFF00) | value); }
  void set_high(int reg, std::uint8_t value) {
    reg_[reg] = static_cast<std::uint16_t>((reg_[reg] & 0x00FF) | value << 8);
  }

  void set_zero(std::uint8_t value) { t_ = static_cast<std::uint8_t>(value == 0 ? t_ | kZero : t_ & ~kZero); }
  [[nodiscard]] bool flag(std::uint8_t mask) const { return (t_ & mask) != 0; }

  // ---- arithmetic: a subtraction is an addition of the complement, as on a 6502 ----
  std::uint8_t add(int left, int right, int carry) {
    const int result = left + right + carry;
    const bool c = (result & 0x100) != 0;
    const bool v = (((left & 0x7F) + (right & 0x7F) + carry) & 0x80) != 0;
    t_ &= static_cast<std::uint8_t>(~(kHalfCarry | kOverflow | kZero | kCarry));
    if ((result & 0xFF) == 0) {
      t_ |= kZero;
    }
    if (c) {
      t_ |= kCarry;
    }
    if ((((left & 0x0F) + (right & 0x0F) + carry) & 0x10) != 0) {
      t_ |= kHalfCarry;
    }
    if (c != v) {
      t_ |= kOverflow;
    }
    return static_cast<std::uint8_t>(result);
  }
  [[nodiscard]] int carry() const { return t_ & kCarry; }
  void adc(std::uint8_t data) { a_ = add(a_, data, carry()); }
  void sbc(std::uint8_t data) { a_ = add(a_, data ^ 0xFF, carry()); }
  void cpa(std::uint8_t left, std::uint8_t right) { add(left, right ^ 0xFF, 1); }
  // The decimal correction is the data sheet's table.
  std::uint8_t decimal_add(int left, int right, int carry_in) {
    const std::uint8_t result = add(left, right, carry_in);
    const bool c = flag(kCarry), h = flag(kHalfCarry);
    const std::uint8_t correction = !c && !h ? 0x9A : !c && h ? 0xA0 : c && !h ? 0xFA : 0x00;
    return static_cast<std::uint8_t>(result + correction);
  }
  void dca(std::uint8_t data) {
    a_ = static_cast<std::uint8_t>(a_ + 0x66);
    a_ = decimal_add(a_, data, carry());
  }
  void dcs(std::uint8_t data) { a_ = decimal_add(a_, data ^ 0xFF, carry()); }
  void load(std::uint8_t data) {
    a_ = data;
    set_zero(a_);
  }
  void and_a(std::uint8_t data) { load(a_ & data); }
  void or_a(std::uint8_t data) { load(a_ | data); }
  void eor_a(std::uint8_t data) { load(a_ ^ data); }
  void bit(std::uint8_t left, std::uint8_t right) { set_zero(left & right); }
  void and_mem(std::uint16_t address, std::uint8_t data, bool me1) {
    data &= mem(address, me1);
    set_zero(data);
    put(address, data, me1);
  }
  void or_mem(std::uint16_t address, std::uint8_t data, bool me1) {
    data |= mem(address, me1);
    set_zero(data);
    put(address, data, me1);
  }
  void add_mem(std::uint16_t address, std::uint8_t data, bool me1) {
    put(address, add(mem(address, me1), data, 0), me1);
  }
  // ADR adds A to a whole register pair, and the carry it leaves is the pair's: the CE-150's ROM adds each byte of a
  // tape to its checksum with it and takes a carry as the read's error (BD97, BD5C), so the low half's carry alone,
  // which goes into the high half, must not stay.
  void adr(int reg) {
    set_low(reg, add(low(reg), a_, 0));
    if (flag(kCarry)) {
      const std::uint8_t upper = static_cast<std::uint8_t>(high(reg) + 1);
      set_high(reg, upper);
      if (upper != 0) {
        t_ &= static_cast<std::uint8_t>(~kCarry);
      }
    }
  }
  void drl(std::uint16_t address, bool me1) {
    const unsigned both = a_ | static_cast<unsigned>(mem(address, me1)) << 8;
    a_ = static_cast<std::uint8_t>(both >> 8);
    put(address, static_cast<std::uint8_t>(both >> 4), me1);
  }
  void drr(std::uint16_t address, bool me1) {
    const unsigned both = mem(address, me1) | static_cast<unsigned>(a_) << 8;
    a_ = static_cast<std::uint8_t>(both);
    put(address, static_cast<std::uint8_t>(both >> 4), me1);
  }
  void shift_flags(bool carry_out, bool half, bool overflow) {
    t_ &= static_cast<std::uint8_t>(~(kHalfCarry | kOverflow | kZero | kCarry));
    if (carry_out) {
      t_ |= kCarry;
    }
    if (a_ == 0) {
      t_ |= kZero;
    }
    if (half) {
      t_ |= kHalfCarry;
    }
    if (overflow) {
      t_ |= kOverflow;
    }
  }
  void shift_left(bool in) {
    const std::uint8_t before = a_;
    a_ = static_cast<std::uint8_t>(before << 1 | (in ? 1 : 0));
    shift_flags((before & 0x80) != 0, (a_ & 0x10) != 0, ((before >> 6 ^ before >> 7) & 1) != 0);
  }
  void shift_right(bool in) {
    const std::uint8_t before = a_;
    a_ = static_cast<std::uint8_t>(before >> 1 | (in ? 0x80 : 0));
    shift_flags((before & 0x01) != 0, (a_ & 0x08) != 0,
                ((before & 1) != 0 && (a_ & 2) != 0) || ((a_ & 1) != 0 && (before & 2) != 0));
  }

  // ---- the stack ----
  void push(std::uint8_t data) { put(s_--, data); }
  void push_word(std::uint16_t data) {
    push(static_cast<std::uint8_t>(data));
    push(static_cast<std::uint8_t>(data >> 8));
  }
  [[nodiscard]] std::uint16_t pop_word() {
    const std::uint16_t value = word_at(static_cast<std::uint16_t>(s_ + 1));
    s_ = static_cast<std::uint16_t>(s_ + 2);
    return value;
  }

  // ---- jumps ----
  void branch(bool taken, bool back) {
    const std::uint8_t distance = fetch();
    if (taken) {
      cycles_ += 3;
      p_ = static_cast<std::uint16_t>(back ? p_ - distance : p_ + distance);
    }
  }
  // A call through the table at FF00.
  void vector(bool taken, std::uint8_t number) {
    if (taken) {
      push_word(p_);
      p_ = word_at(static_cast<std::uint16_t>(0xFF00 + number));
      cycles_ += 13;
    }
    t_ &= static_cast<std::uint8_t>(~kZero);
  }
  [[nodiscard]] bool condition(int number) const {
    switch (number & 7) {
    case 0:
      return !flag(kCarry);
    case 1:
      return flag(kCarry);
    case 2:
      return !flag(kHalfCarry);
    case 3:
      return flag(kHalfCarry);
    case 4:
      return !flag(kZero);
    case 5:
      return flag(kZero);
    case 6:
      return !flag(kOverflow);
    default:
      return flag(kOverflow);
    }
  }

  // ---- interrupts and the timer ----
  void enter(std::uint16_t vector_address) {
    push(t_);
    t_ &= static_cast<std::uint8_t>(~kInterruptEnable);
    push_word(p_);
    p_ = word_at(vector_address);
    halted_ = false;
    cycles_ = 19;
  }
  bool take_interrupt() {
    if (requests_[0] != 0) {
      requests_[0] = 0;
      enter(0xFFFC);
      return true;
    }
    if (!flag(kInterruptEnable)) {
      return false;
    }
    if (requests_[1] != 0) {
      requests_[1] = 0;
      enter(0xFFFA);
      return true;
    }
    if (requests_[2] != 0) {
      requests_[2] = 0;
      enter(0xFFF8);
      return true;
    }
    return false;
  }
  // A polynomial counter (the technical manual's table): the new bit is bit 8 exclusive-or bit 3. Zero stays zero.
  void run_timer(int cycles) {
    divider_ += cycles;
    while (divider_ >= kTimerCycles) {
      divider_ -= kTimerCycles;
      timer_ = static_cast<std::uint16_t>((timer_ << 1 & 0x1FF) | ((timer_ >> 8 ^ timer_ >> 3) & 1));
      if (timer_ == 0x1FF) {
        requests_[1] = 1;
      }
    }
  }

  // ---- the instructions ----
  // The sixteen operations that 00-2F apply to a register and the byte it points at.
  void register_group(int reg, int operation, bool me1) {
    const std::uint16_t address = reg_[reg];
    switch (operation) {
    case 0x0:
      sbc(low(reg));
      cycles_ = 6;
      break;
    case 0x1:
      sbc(mem(address, me1));
      cycles_ = 7;
      break;
    case 0x2:
      adc(low(reg));
      cycles_ = 6;
      break;
    case 0x3:
      adc(mem(address, me1));
      cycles_ = 7;
      break;
    case 0x4:
      load(low(reg));
      cycles_ = 5;
      break;
    case 0x5:
      load(mem(address, me1));
      cycles_ = 6;
      break;
    case 0x6:
      cpa(a_, low(reg));
      cycles_ = 6;
      break;
    case 0x7:
      cpa(a_, mem(address, me1));
      cycles_ = 7;
      break;
    case 0x8:
      set_high(reg, a_);
      cycles_ = 5;
      break;
    case 0x9:
      and_a(mem(address, me1));
      cycles_ = 7;
      break;
    case 0xA:
      set_low(reg, a_);
      cycles_ = 5;
      break;
    case 0xB:
      or_a(mem(address, me1));
      cycles_ = 7;
      break;
    case 0xC:
      dcs(mem(address, me1));
      cycles_ = 13;
      break;
    case 0xD:
      eor_a(mem(address, me1));
      cycles_ = 7;
      break;
    case 0xE:
      put(address, a_, me1);
      cycles_ = 6;
      break;
    default:
      bit(mem(address, me1), a_);
      cycles_ = 7;
      break;
    }
  }
  // The operations of A1-AF on a byte at an address that follows.
  void absolute_group(int operation, bool me1) {
    const std::uint16_t address = fetch_word();
    cycles_ = 13;
    switch (operation) {
    case 0x1:
      sbc(mem(address, me1));
      break;
    case 0x3:
      adc(mem(address, me1));
      break;
    case 0x5:
      load(mem(address, me1));
      cycles_ = 12;
      break;
    case 0x7:
      cpa(a_, mem(address, me1));
      break;
    case 0x9:
      and_a(mem(address, me1));
      break;
    case 0xB:
      or_a(mem(address, me1));
      break;
    case 0xD:
      eor_a(mem(address, me1));
      break;
    case 0xE:
      put(address, a_, me1);
      cycles_ = 12;
      break;
    default:
      bit(mem(address, me1), a_);
      break;
    }
  }
  // 49, 4B, 4D, 4F and E9, EB, ED, EF: a byte in memory with a byte that follows.
  void memory_immediate(std::uint16_t address, int operation, bool me1) {
    const std::uint8_t data = fetch();
    switch (operation) {
    case 0x9:
      and_mem(address, data, me1);
      break;
    case 0xB:
      or_mem(address, data, me1);
      break;
    case 0xD:
      bit(mem(address, me1), data);
      break;
    default:
      add_mem(address, data, me1);
      break;
    }
  }

  void instruction() {
    const std::uint8_t op = fetch();
    const int n = op & 0x0F;
    if (op < 0x30) {
      register_group(op >> 4, n, false);
      return;
    }
    if (op >= 0x40 && op < 0x70) {
      const int reg = (op >> 4) - 4;
      switch (n) {
      case 0x0:
        set_low(reg, add(low(reg), 1, 0));
        cycles_ = 5;
        break;
      case 0x1: // SIN
        put(reg_[reg]++, a_);
        cycles_ = 6;
        break;
      case 0x2:
        set_low(reg, add(low(reg), 0xFF, 0));
        cycles_ = 5;
        break;
      case 0x3: // SDE
        put(reg_[reg]--, a_);
        cycles_ = 6;
        break;
      case 0x4:
        ++reg_[reg];
        cycles_ = 5;
        break;
      case 0x5: // LIN
        load(mem(reg_[reg]++));
        cycles_ = 6;
        break;
      case 0x6:
        --reg_[reg];
        cycles_ = 5;
        break;
      case 0x7: // LDE
        load(mem(reg_[reg]--));
        cycles_ = 6;
        break;
      case 0x8:
        set_high(reg, fetch());
        cycles_ = 6;
        break;
      case 0xA:
        set_low(reg, fetch());
        cycles_ = 6;
        break;
      case 0xC:
        cpa(high(reg), fetch());
        cycles_ = 7;
        break;
      case 0xE:
        cpa(low(reg), fetch());
        cycles_ = 7;
        break;
      default:
        memory_immediate(reg_[reg], n, false);
        cycles_ = n == 0xD ? 10 : 13;
        break;
      }
      return;
    }
    if (op >= 0xC0 && (op & 1) == 0) { // a call through the table, by the opcode itself
      cycles_ = 4;
      vector(true, op);
      return;
    }
    if (op >= 0x80 && op < 0xA0 && (op & 1) != 0) { // the branches: forwards from 81, backwards from 91
      const bool back = op >= 0x90;
      cycles_ = 8;
      branch(condition(n >> 1), back);
      return;
    }
    switch (op) {
    case 0x38: // NOP
      cycles_ = 5;
      break;
    case 0x80:
    case 0x90:
    case 0xA0:
      sbc(high((op >> 4) - 8));
      cycles_ = 6;
      break;
    case 0x82:
    case 0x92:
    case 0xA2:
      adc(high((op >> 4) - 8));
      cycles_ = 6;
      break;
    case 0x84:
    case 0x94:
    case 0xA4:
      load(high((op >> 4) - 8));
      cycles_ = 5;
      break;
    case 0x86:
    case 0x96:
    case 0xA6:
      cpa(a_, high((op >> 4) - 8));
      cycles_ = 6;
      break;
    case 0x88: { // LOP: count UL down and go back until it passes zero
      cycles_ = 8;
      const std::uint8_t count = low(kU);
      set_low(kU, static_cast<std::uint8_t>(count - 1));
      branch(count != 0, true);
      break;
    }
    case 0x8A: // RTI
      p_ = pop_word();
      t_ = mem(++s_);
      cycles_ = 14;
      break;
    case 0x8C:
    case 0x9C:
    case 0xAC:
      dca(mem(reg_[(op >> 4) - 8]));
      cycles_ = 15;
      break;
    case 0x8E: // BCH forwards
      cycles_ = 5;
      branch(true, false);
      break;
    case 0x9E: // BCH backwards
      cycles_ = 6;
      branch(true, true);
      break;
    case 0x9A: // RTN
      p_ = pop_word();
      cycles_ = 11;
      break;
    case 0xA1:
    case 0xA3:
    case 0xA5:
    case 0xA7:
    case 0xA9:
    case 0xAB:
    case 0xAD:
    case 0xAE:
    case 0xAF:
      absolute_group(n, false);
      break;
    case 0xA8: // SPV
      pv_ = true;
      cycles_ = 4;
      break;
    case 0xAA:
      s_ = fetch_word();
      cycles_ = 6;
      break;
    case 0xB1:
      sbc(fetch());
      cycles_ = 7;
      break;
    case 0xB3:
      adc(fetch());
      cycles_ = 7;
      break;
    case 0xB5:
      load(fetch());
      cycles_ = 6;
      break;
    case 0xB7:
      cpa(a_, fetch());
      cycles_ = 7;
      break;
    case 0xB8: // RPV
      pv_ = false;
      cycles_ = 4;
      break;
    case 0xB9:
      and_a(fetch());
      cycles_ = 7;
      break;
    case 0xBA: // JMP
      p_ = fetch_word();
      cycles_ = 12;
      break;
    case 0xBB:
      or_a(fetch());
      cycles_ = 7;
      break;
    case 0xBD:
      eor_a(fetch());
      cycles_ = 7;
      break;
    case 0xBE: { // SJP
      const std::uint16_t target = fetch_word();
      push_word(p_);
      p_ = target;
      cycles_ = 19;
      break;
    }
    case 0xBF:
      bit(a_, fetch());
      cycles_ = 7;
      break;
    case 0xC1:
    case 0xC3:
    case 0xC5:
    case 0xC7:
    case 0xC9:
    case 0xCB:
    case 0xCF: { // a call through the table on a condition; CD is the one without
      cycles_ = 8;
      const std::uint8_t number = fetch();
      vector(condition(n >> 1), number);
      break;
    }
    case 0xCD: {
      cycles_ = 7;
      const std::uint8_t number = fetch();
      vector(true, number);
      break;
    }
    case 0xD1: // ROR
      shift_right(flag(kCarry));
      cycles_ = 6;
      break;
    case 0xD3:
      drr(reg_[kX], false);
      cycles_ = 12;
      break;
    case 0xD5: // SHR
      shift_right(false);
      cycles_ = 6;
      break;
    case 0xD7:
      drl(reg_[kX], false);
      cycles_ = 12;
      break;
    case 0xD9: // SHL
      shift_left(false);
      cycles_ = 6;
      break;
    case 0xDB: // ROL
      shift_left(flag(kCarry));
      cycles_ = 6;
      break;
    case 0xDD:
      a_ = add(a_, 1, 0);
      cycles_ = 5;
      break;
    case 0xDF:
      a_ = add(a_, 0xFF, 0);
      cycles_ = 5;
      break;
    case 0xE1: // SPU
      pu_ = true;
      cycles_ = 4;
      break;
    case 0xE3: // RPU
      pu_ = false;
      cycles_ = 4;
      break;
    case 0xE9:
    case 0xEB:
    case 0xED:
    case 0xEF: {
      const std::uint16_t address = fetch_word();
      memory_immediate(address, n, false);
      cycles_ = n == 0xD ? 16 : 19;
      break;
    }
    case 0xF1: // AEX
      a_ = static_cast<std::uint8_t>(a_ << 4 | a_ >> 4);
      cycles_ = 6;
      break;
    case 0xF5: // TIN
      put(reg_[kY]++, mem(reg_[kX]++));
      cycles_ = 7;
      break;
    case 0xF7: // CIN
      cpa(a_, mem(reg_[kX]++));
      cycles_ = 7;
      break;
    case 0xF9: // REC
      t_ &= static_cast<std::uint8_t>(~kCarry);
      cycles_ = 4;
      break;
    case 0xFB: // SEC
      t_ |= kCarry;
      cycles_ = 4;
      break;
    case 0xFD:
      second_page();
      break;
    default: // not an instruction
      cycles_ = 4;
      break;
    }
  }

  // The instructions after FD: the same operations on the second space, and the rest.
  void second_page() {
    const std::uint8_t op = fetch();
    const int n = op & 0x0F;
    if (op < 0x30) {
      const int reg = op >> 4;
      switch (n) {
      case 0x8: // LDX
        reg_[kX] = reg_[reg];
        cycles_ = 11;
        break;
      case 0xA:
        reg_[reg] = pop_word();
        cycles_ = 15;
        break;
      case 0x1:
      case 0x3:
      case 0x5:
      case 0x7:
      case 0x9:
      case 0xB:
      case 0xC:
      case 0xD:
      case 0xE:
      case 0xF:
        register_group(reg, n, true);
        cycles_ += 4;
        break;
      default:
        cycles_ = 8;
        break;
      }
      return;
    }
    if (op >= 0x40 && op < 0x70) {
      const int reg = (op >> 4) - 4;
      switch (n) {
      case 0x0:
        set_high(reg, add(high(reg), 1, 0));
        cycles_ = 9;
        return;
      case 0x2:
        set_high(reg, add(high(reg), 0xFF, 0));
        cycles_ = 9;
        return;
      case 0x9:
      case 0xB:
      case 0xD:
      case 0xF:
        memory_immediate(reg_[reg], n, true);
        cycles_ = n == 0xD ? 14 : 17;
        return;
      default:
        break;
      }
    }
    switch (op) {
    case 0x48: // LDX S
      reg_[kX] = s_;
      cycles_ = 11;
      break;
    case 0x4A: // STX X
      cycles_ = 11;
      break;
    case 0x4C: // OFF
      bf_ = false;
      cycles_ = 8;
      break;
    case 0x4E: // STX S
      s_ = reg_[kX];
      cycles_ = 11;
      break;
    case 0x58: // LDX P
      reg_[kX] = p_;
      cycles_ = 11;
      break;
    case 0x5A:
      reg_[kY] = reg_[kX];
      cycles_ = 11;
      break;
    case 0x5E: // STX P
      p_ = reg_[kX];
      cycles_ = 11;
      break;
    case 0x6A:
      reg_[kU] = reg_[kX];
      cycles_ = 11;
      break;
    case 0x81: // SIE
      t_ |= kInterruptEnable;
      cycles_ = 8;
      break;
    case 0x88:
    case 0x98:
    case 0xA8:
      push_word(reg_[(op >> 4) - 8]);
      cycles_ = 14;
      break;
    case 0x8A: // POP A
      load(mem(++s_));
      cycles_ = 12;
      break;
    case 0x8C:
    case 0x9C:
    case 0xAC:
      dca(mem(reg_[(op >> 4) - 8], true));
      cycles_ = 19;
      break;
    case 0x8E: // CDV
      divider_ = 0;
      cycles_ = 8;
      break;
    case 0xA1:
    case 0xA3:
    case 0xA5:
    case 0xA7:
    case 0xA9:
    case 0xAB:
    case 0xAD:
    case 0xAE:
    case 0xAF:
      absolute_group(n, true);
      cycles_ += 4;
      break;
    case 0xAA: // LDA T
      load(t_);
      cycles_ = 9;
      break;
    case 0xB1: // HLT
      halted_ = true;
      cycles_ = 8;
      break;
    case 0xBA: // ITA
      load(link_.input());
      cycles_ = 9;
      break;
    case 0xBE: // RIE
      t_ &= static_cast<std::uint8_t>(~kInterruptEnable);
      cycles_ = 8;
      break;
    case 0xC0: // RDP
      display_ = false;
      cycles_ = 8;
      break;
    case 0xC1: // SDP
      display_ = true;
      cycles_ = 8;
      break;
    case 0xC8:
      push(a_);
      cycles_ = 11;
      break;
    case 0xCA:
    case 0xDA:
    case 0xEA:
      adr((op >> 4) - 0xC);
      cycles_ = 11;
      break;
    case 0xCC: // ATP: the accumulator on the data bus
      cycles_ = 9;
      break;
    case 0xCE: // AM0
      timer_ = a_;
      cycles_ = 9;
      break;
    case 0xDE: // AM1
      timer_ = static_cast<std::uint16_t>(a_ | 0x100);
      cycles_ = 9;
      break;
    case 0xD3:
      drr(reg_[kX], true);
      cycles_ = 16;
      break;
    case 0xD7:
      drl(reg_[kX], true);
      cycles_ = 16;
      break;
    case 0xE9:
    case 0xEB:
    case 0xED:
    case 0xEF: {
      const std::uint16_t address = fetch_word();
      memory_immediate(address, n, true);
      cycles_ = n == 0xD ? 20 : 23;
      break;
    }
    case 0xEC: // ATT
      t_ = a_;
      cycles_ = 9;
      break;
    default:
      cycles_ = 8;
      break;
    }
  }

  Link& link_;
  std::array<std::uint16_t, 3> reg_{}; // X, Y, U
  std::uint16_t p_ = 0;
  std::uint16_t s_ = 0;
  std::uint8_t a_ = 0;
  std::uint8_t t_ = 0;
  std::uint16_t timer_ = 0;
  int divider_ = 0;
  int cycles_ = 0;
  std::uint64_t total_cycles_ = 0;
  bool pu_ = false;
  bool pv_ = false;
  bool display_ = false;
  bool bf_ = true;
  bool halted_ = false;
  bool mi_ = false;
  bool fetching_ = false;
  bool nmi_ = false;
  std::array<std::uint8_t, 3> requests_{}; // the non-maskable, the timer's, the maskable
};

} // namespace vitrine::devices
