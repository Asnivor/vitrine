// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Ernesto Corvi
// Derived from: MAME @ db241df3f0 src/devices/cpu/mb88xx/mb88xx.cpp (BSD-3-Clause)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Rewritten for Vitrine as a template on the
// machine, with the serial port counted in machine cycles.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace vitrine::devices {

// Fujitsu's MB8841, of the MB8840 family of 4-bit controllers: 2 KB of program, 128 digits of memory, four inputs K,
// four outputs P, eight outputs O, four ports R of four lines, a timer, a serial port and interrupts.
//
// The machine gives:
//
//   std::uint8_t k_in();
//   std::uint8_t r_in(unsigned port);
//   void r_out(unsigned port, std::uint8_t value);
//   void p_out(std::uint8_t value);
//   void o_out(std::uint8_t index);       // the accumulator, and the carry as bit 4: the chip's own table comes after
//   bool serial_in();
//   void instruction(std::uint16_t pc);   // before each, for debugging
template <class Link>
class Mb8841 {
public:
  static constexpr int kPeriods = 6; // of the clock, to a cycle
  static constexpr std::size_t kRomBytes = 0x800;
  static constexpr std::uint16_t kPcMask = 0x7FF;

  explicit Mb8841(Link link) : link_(link) {}

  // `rom` has kRomBytes and has to outlive this.
  void set_rom(std::span<const std::uint8_t> rom) { rom_ = rom; }
  [[nodiscard]] std::uint8_t rom_byte(std::uint32_t address) const { return rom_[address & kPcMask]; }

  void reset() {
    pc_ = 0;
    stack_ = {};
    level_ = 0;
    a_ = 0;
    x_ = 0;
    y_ = 0;
    status_ = true;
    zero_ = false;
    carry_ = false;
    overflow_ = false;
    received_ = false;
    enabled_ = 0;
    timer_ = 0;
    prescaler_ = 0;
    serial_ = 0;
    serial_bits_ = 0;
    pending_ = 0;
    in_interrupt_ = false;
  }

  // One instruction, and the interrupt that may follow it. Returns the cycles.
  int step() {
    link_.instruction(pc_);
    const std::uint8_t opcode = fetch();
    cycles_ = 1;
    execute(opcode);
    pass(cycles_);
    if (!in_interrupt_ && (pending_ & enabled_) != 0) {
      constexpr int kEntry = 3; // a guess, as in MAME
      interrupt();
      pass(kEntry);
      cycles_ += kEntry;
    }
    return cycles_;
  }

  // The pin of the interrupt, where true is its active level.
  void set_irq(bool active) {
    if (!irq_ && active) {
      pending_ = static_cast<std::uint8_t>(pending_ | (enabled_ & kExternal));
    }
    irq_ = active;
  }
  // The pin that the timer can count.
  void set_tc(bool high) {
    if (tc_ && !high && (enabled_ & kCountPin) != 0) {
      count();
    }
    tc_ = high;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("mb8841", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("stack", std::span(stack_));
      archive.sync("pc", pc_);
      archive.sync("level", level_);
      archive.sync("a", a_);
      archive.sync("x", x_);
      archive.sync("y", y_);
      archive.sync("status", status_);
      archive.sync("zero", zero_);
      archive.sync("carry", carry_);
      archive.sync("overflow", overflow_);
      archive.sync("received", received_);
      archive.sync("enabled", enabled_);
      archive.sync("timer", timer_);
      archive.sync("prescaler", prescaler_);
      archive.sync("serial", serial_);
      archive.sync("serial_bits", serial_bits_);
      archive.sync("pending", pending_);
      archive.sync("in_interrupt", in_interrupt_);
      archive.sync("irq", irq_);
      archive.sync("tc", tc_);
    });
    pc_ &= kPcMask;
    level_ &= 3;
    x_ &= kDigit;
    y_ &= kDigit;
  }

  // A digit to a byte: eight files of sixteen.
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::uint16_t pc() const { return pc_; }
  [[nodiscard]] std::uint8_t a() const { return a_; }
  [[nodiscard]] std::uint8_t x() const { return x_; }
  [[nodiscard]] std::uint8_t y() const { return y_; }
  [[nodiscard]] std::uint8_t timer() const { return timer_; }
  // Status, zero and carry, from bit 0 on.
  [[nodiscard]] std::uint8_t flags() const {
    return static_cast<std::uint8_t>((status_ ? 1 : 0) | (zero_ ? 2 : 0) | (carry_ ? 4 : 0));
  }
  void set_pc(std::uint16_t value) { pc_ = value & kPcMask; }
  void set_a(std::uint8_t value) { a_ = value & kDigit; }
  void set_x(std::uint8_t value) { x_ = value & kDigit; }
  void set_y(std::uint8_t value) { y_ = value & kDigit; }
  void set_flags(std::uint8_t value) {
    status_ = (value & 1) != 0;
    zero_ = (value & 2) != 0;
    carry_ = (value & 4) != 0;
  }

private:
  static constexpr std::uint8_t kDigit = 0x0F;
  static constexpr std::uint8_t kFiles = 7;
  static constexpr unsigned kPage = 0x3F; // its places
  // What EN and DIS switch, of which the first three are the interrupts.
  static constexpr std::uint8_t kSerial = 0x01;
  static constexpr std::uint8_t kTimer = 0x02;
  static constexpr std::uint8_t kExternal = 0x04;
  static constexpr std::uint8_t kSerialClock = 0x30; // two bits, of which MAME knows only 2
  static constexpr std::uint8_t kCountPin = 0x40;
  static constexpr std::uint8_t kCountClock = 0x80;

  [[nodiscard]] std::uint8_t fetch() {
    const std::uint8_t byte = rom_byte(pc_);
    pc_ = (pc_ + 1) & kPcMask;
    return byte;
  }
  [[nodiscard]] std::uint8_t& memory() { return ram_[static_cast<std::size_t>(x_ & kFiles) << 4 | y_]; }

  void count() {
    ++timer_;
    if (timer_ == 0) {
      overflow_ = true;
      pending_ |= kTimer;
    }
  }
  void pass(int cycles) {
    constexpr int kPrescale = 32; // a guess, as in MAME
    if ((enabled_ & kCountClock) != 0) {
      prescaler_ += cycles;
      while (prescaler_ >= kPrescale) {
        prescaler_ -= kPrescale;
        count();
      }
    }
    if ((enabled_ & kSerialClock) != 0) {
      for (int cycle = 0; cycle < cycles && !received_; ++cycle) {
        serial_ = static_cast<std::uint8_t>(serial_ >> 1 | (link_.serial_in() ? 8 : 0));
        if (++serial_bits_ >= 4) {
          received_ = true;
          pending_ |= kSerial;
        }
      }
    }
  }
  void interrupt() {
    const unsigned asked = pending_ & enabled_;
    in_interrupt_ = true;
    push(static_cast<std::uint16_t>(pc_ | (status_ ? 0x2000 : 0) | (zero_ ? 0x4000 : 0) | (carry_ ? 0x8000 : 0)));
    pc_ = static_cast<std::uint16_t>((asked & kExternal) != 0 ? 2 : (asked & kTimer) != 0 ? 4 : 6);
    status_ = true;
    pending_ = 0;
  }
  void push(std::uint16_t value) {
    stack_[level_] = value;
    level_ = (level_ + 1) & 3;
  }
  std::uint16_t pop() {
    level_ = (level_ - 1) & 3;
    pc_ = stack_[level_] & kPcMask;
    return stack_[level_];
  }

  // The status is what jumps and calls ask, and most instructions leave it set.
  void set_zero(unsigned value) { zero_ = value == 0; }
  void set_nonzero_status(unsigned value) {
    zero_ = value == 0;
    status_ = !zero_;
  }
  // A sum or difference of five bits: the status is off with a carry.
  [[nodiscard]] std::uint8_t without_carry(unsigned value) {
    status_ = (value & 0x10) == 0;
    return static_cast<std::uint8_t>(value & kDigit);
  }
  void to_a(unsigned value) {
    a_ = without_carry(value);
    carry_ = !status_;
  }
  void compare(unsigned value, unsigned with) {
    const unsigned difference = value - with;
    carry_ = (difference & 0x10) != 0;
    set_nonzero_status(difference & kDigit);
  }
  void load(std::uint8_t& reg, std::uint8_t value) {
    reg = value;
    set_zero(value);
  }

  void execute(std::uint8_t opcode) {
    const std::uint8_t number = opcode & kDigit;
    const bool before = status_;
    status_ = true;
    switch (opcode >> 4) {
    case 0x0:
      on_memory(opcode);
      break;
    case 0x1:
      on_accumulator(opcode);
      break;
    case 0x2:
      on_flags(opcode);
      break;
    case 0x3:
      on_bits(opcode);
      break;
    case 0x4:
      on_direct_bits(opcode);
      break;
    case 0x5:
      if (number >= 8) { // LXI
        load(x_, number & kFiles);
      } else { // XD and XYD, with the first digits of the memory
        std::uint8_t& reg = number < 4 ? a_ : y_;
        std::swap(reg, ram_[number]);
        set_zero(reg);
      }
      break;
    case 0x6: { // CALL and JPL
      const auto to = static_cast<std::uint16_t>((opcode & 7u) << 8 | fetch());
      ++cycles_;
      if (before) {
        if (number < 8) {
          push(pc_);
        }
        pc_ = to;
      }
      break;
    }
    case 0x7: // AI
      to_a(unsigned{a_} + number);
      set_zero(a_);
      break;
    case 0x8: // LYI
      load(y_, number);
      break;
    case 0x9: // LI
      load(a_, number);
      break;
    case 0xA: // CYI
      compare(number, y_);
      break;
    case 0xB: // CI
      compare(number, a_);
      break;
    default: // JMP, in the page
      if (before) {
        pc_ = static_cast<std::uint16_t>((pc_ & ~kPage) | (opcode & kPage));
      }
      break;
    }
  }

  void on_memory(std::uint8_t opcode) {
    switch (opcode) {
    case 0x01: // OUTO
      link_.o_out(static_cast<std::uint8_t>((carry_ ? 0x10 : 0) | a_));
      break;
    case 0x02: // OUTP
      link_.p_out(a_);
      break;
    case 0x03: // OUTR
      link_.r_out(y_ & 3u, a_);
      break;
    case 0x04: // TAY
      y_ = a_;
      break;
    case 0x05: // TATH
      timer_ = static_cast<std::uint8_t>(a_ << 4 | (timer_ & kDigit));
      break;
    case 0x06: // TATL
      timer_ = static_cast<std::uint8_t>((timer_ & 0xF0) | a_);
      break;
    case 0x07: // TAS
      serial_ = a_;
      break;
    case 0x0A: // STIC
      memory() = a_;
      [[fallthrough]];
    case 0x08: // ICY
      y_ = without_carry(y_ + 1u);
      set_zero(y_);
      break;
    case 0x09: // ICM
      memory() = without_carry(memory() + 1u);
      set_zero(memory());
      break;
    case 0x0B: // X
      std::swap(a_, memory());
      set_zero(a_);
      break;
    case 0x0C: // ROL
      to_a(unsigned{a_} << 1 | (carry_ ? 1u : 0u));
      set_zero(a_);
      break;
    case 0x0D: // L
      load(a_, memory());
      break;
    case 0x0E: // ADC
      to_a(unsigned{a_} + memory() + (carry_ ? 1u : 0u));
      set_zero(a_);
      break;
    case 0x0F: // AND
      a_ = static_cast<std::uint8_t>(a_ & memory());
      set_nonzero_status(a_);
      break;
    default: // NOP
      break;
    }
  }

  void on_accumulator(std::uint8_t opcode) {
    switch (opcode) {
    case 0x10: // DAA
    case 0x11: // DAS
      to_a(unsigned{a_} + (carry_ || a_ > 9 ? (opcode == 0x10 ? 6u : 10u) : 0u));
      break;
    case 0x12: // INK
      load(a_, link_.k_in() & kDigit);
      break;
    case 0x13: // INR
      load(a_, link_.r_in(y_ & 3u) & kDigit);
      break;
    case 0x14: // TYA
      load(a_, y_);
      break;
    case 0x15: // TTHA
      load(a_, static_cast<std::uint8_t>(timer_ >> 4));
      break;
    case 0x16: // TTLA
      load(a_, timer_ & kDigit);
      break;
    case 0x17: // TSA
      load(a_, serial_);
      break;
    case 0x18: // DCY, which leaves the zero flag
      y_ = without_carry(y_ - 1u);
      break;
    case 0x19: // DCM
      memory() = without_carry(memory() - 1u);
      set_zero(memory());
      break;
    case 0x1A: // STDC
      memory() = a_;
      y_ = without_carry(y_ - 1u);
      set_zero(y_);
      break;
    case 0x1B: { // XX
      const std::uint8_t old = x_;
      x_ = a_;
      load(a_, old);
      break;
    }
    case 0x1C: { // ROR
      const unsigned wide = a_ | (carry_ ? 0x10u : 0u);
      carry_ = (wide & 1) != 0;
      status_ = !carry_;
      load(a_, static_cast<std::uint8_t>(wide >> 1));
      break;
    }
    case 0x1D: // ST
      memory() = a_;
      break;
    case 0x1E: // SBC
      to_a(unsigned{memory()} - a_ - (carry_ ? 1u : 0u));
      set_zero(a_);
      break;
    default: // OR
      a_ = static_cast<std::uint8_t>(a_ | memory());
      set_nonzero_status(a_);
      break;
    }
  }

  void on_flags(std::uint8_t opcode) {
    const unsigned port = unsigned{y_} >> 2;
    const unsigned line = 1u << (y_ & 3);
    switch (opcode) {
    case 0x20: // SETR
      link_.r_out(port, static_cast<std::uint8_t>((link_.r_in(port) & kDigit) | line));
      break;
    case 0x22: // RSTR
      link_.r_out(port, static_cast<std::uint8_t>(link_.r_in(port) & kDigit & ~line));
      break;
    case 0x21: // SETC and RSTC
    case 0x23:
      carry_ = opcode == 0x21;
      break;
    case 0x24: // TSTR; the tests turn the status off if what they look at is on
      status_ = (link_.r_in(port) & line) == 0;
      break;
    case 0x25: // TSTI
      status_ = !irq_;
      break;
    case 0x26: // TSTV
      status_ = !overflow_;
      overflow_ = false;
      break;
    case 0x27: // TSTS
      status_ = !received_;
      if (received_) {
        serial_bits_ = 0;
      }
      received_ = false;
      break;
    case 0x28: // TSTC
      status_ = !carry_;
      break;
    case 0x29: // TSTZ
      status_ = !zero_;
      break;
    case 0x2A: // STS
      memory() = serial_;
      set_zero(serial_);
      break;
    case 0x2B: // LS
      load(serial_, memory());
      break;
    case 0x2C: // RTS
      pop();
      break;
    case 0x2D: // NEG, which leaves the zero flag
      a_ = static_cast<std::uint8_t>((16u - a_) & kDigit);
      status_ = a_ != 0;
      break;
    case 0x2E: // C
      compare(memory(), a_);
      break;
    default: // EOR
      a_ = static_cast<std::uint8_t>(a_ ^ memory());
      set_nonzero_status(a_);
      break;
    }
  }

  void on_bits(std::uint8_t opcode) {
    const unsigned bit = 1u << (opcode & 3);
    switch (opcode >> 2 & 3) {
    case 0: // SBIT
      memory() = static_cast<std::uint8_t>(memory() | bit);
      return;
    case 1: // RBIT
      memory() = static_cast<std::uint8_t>(memory() & ~bit);
      return;
    case 2: // TBIT
      status_ = (memory() & bit) == 0;
      return;
    default:
      break;
    }
    if (opcode == 0x3C) { // RTI
      const unsigned was = pop();
      in_interrupt_ = false;
      status_ = (was & 0x2000) != 0;
      zero_ = (was & 0x4000) != 0;
      carry_ = (was & 0x8000) != 0;
      return;
    }
    const std::uint8_t operand = fetch();
    ++cycles_;
    if (opcode == 0x3D) { // JPA
      pc_ = static_cast<std::uint16_t>((operand & 0x1F) << 6 | a_ << 2);
    } else if (opcode == 0x3E) { // EN
      enabled_ = static_cast<std::uint8_t>(enabled_ | operand);
    } else { // DIS
      enabled_ = static_cast<std::uint8_t>(enabled_ & ~operand);
    }
  }
  void on_direct_bits(std::uint8_t opcode) {
    constexpr unsigned kTested = 2; // the port that TSTD reads, while the others are on the first
    const unsigned bit = 1u << (opcode & 3);
    switch (opcode >> 2 & 3) {
    case 0: // SETD
      link_.r_out(0, static_cast<std::uint8_t>((link_.r_in(0) & kDigit) | bit));
      break;
    case 1: // RSTD
      link_.r_out(0, static_cast<std::uint8_t>(link_.r_in(0) & kDigit & ~bit));
      break;
    case 2: // TSTD
      status_ = (link_.r_in(kTested) & bit) == 0;
      break;
    default: // TBA
      status_ = (a_ & bit) == 0;
      break;
    }
  }

  Link link_;
  std::span<const std::uint8_t> rom_;
  std::array<std::uint8_t, 0x80> ram_{};
  std::array<std::uint16_t, 4> stack_{}; // an interrupt's has the flags in it as well
  std::uint16_t pc_ = 0;
  std::uint8_t level_ = 0; // of the stack
  std::uint8_t a_ = 0;
  std::uint8_t x_ = 0;
  std::uint8_t y_ = 0;
  bool status_ = true;
  bool zero_ = false;
  bool carry_ = false;
  bool overflow_ = false; // of the timer
  bool received_ = false;
  std::uint8_t enabled_ = 0;
  std::uint8_t timer_ = 0;
  int prescaler_ = 0;
  std::uint8_t serial_ = 0;
  std::uint8_t serial_bits_ = 0;
  std::uint8_t pending_ = 0;
  bool in_interrupt_ = false;
  bool irq_ = false;
  bool tc_ = false;
  int cycles_ = 0;
};

} // namespace vitrine::devices
