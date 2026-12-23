// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// National Semiconductor's COP420, the 4-bit controller of 1977: 1K of ROM, 64 nibbles of RAM, a three-level stack, a
// serial register that doubles as a counter, and four ports. With its MICROBUS option a host processor writes and reads
// the Q register as it would a peripheral's, and G0 tells it that the byte was taken.
//
// One step() is one instruction cycle: a quarter, eighth or sixteenth of the oscillator by a mask option, which is the
// machine's business. Written from the COP400 family data sheets and from facts in MAME's COP400 (src/devices/cpu/cop400,
// BSD-3-Clause, Curt Coder).
//
// What the chip asks of the machine:
//
//   std::uint8_t read_g();  std::uint8_t read_in();  std::uint8_t read_l();  bool read_si();
//   void write_g(std::uint8_t value);  void write_d(std::uint8_t value);
//   void clock_out(bool so);           // a pulse on SK, with SO as it stands
//   void instruction(std::uint16_t pc);  // before each, for debugging
template <class Link>
class Cop420 {
public:
  static constexpr std::size_t kRomSize = 0x400;
  static constexpr std::size_t kRamSize = 0x40;

  // EN, by the LEI instruction.
  enum Enable : std::uint8_t {
    kCounter = 0x01,        // SIO counts falling edges on SI; clear: it shifts
    kInterrupt = 0x02,      // on a falling edge of IN1
    kDriveL = 0x04,         // Q onto the L pins
    kSerialOut = 0x08,
  };

  Cop420(Link& link, std::span<const std::uint8_t, kRomSize> rom) : link_(link), rom_(rom) {}

  void power_on() {
    ram_.fill(0);
    reset();
  }

  void reset() {
    pc_ = 0;
    a_ = 0;
    b_ = 0;
    carry_ = false;
    enable_ = 0;
    clock_enabled_ = true;
    timer_ = 0;
    timer_overflowed_ = true;
    skipping_ = false;
    after_lbi_ = false;
    second_byte_ = false;
    write_d(0);
    write_g(0);
  }

  void step() {
    if (!second_byte_ && !skipping_) {
      link_.instruction(pc_);
    }
    if ((enable_ & kCounter) == 0 && clock_enabled_) {
      link_.clock_out(serial_out_);
    }
    const std::uint8_t byte = rom_[pc_];
    pc_ = (pc_ + 1) & kPcMask;
    if (!second_byte_) {
      opcode_ = byte;
    }
    if (!second_byte_ && interrupt_waits() && !changes_flow(opcode_) && !after_lbi_) {
      edges_ = static_cast<std::uint8_t>(edges_ & ~kInterruptInput);
      skip_after_interrupt_ = skipping_;
      skipping_ = false;
      push();
      pc_ = kInterruptAddress;
      enable_ = static_cast<std::uint8_t>(enable_ & ~kInterrupt);
    } else if (!second_byte_ && has_two_bytes(opcode_)) {
      second_byte_ = true;
    } else if (skipping_) {
      skipping_ = false;
      second_byte_ = false;
    } else if (!second_byte_ && (opcode_ == kJid || opcode_ == kLqid)) {
      // the operand comes from the ROM at A and M, in this quarter of it
      if (opcode_ == kLqid) {
        push();
      }
      pc_ = static_cast<std::uint16_t>((pc_ & kPageMask) | (a_ << 4) | memory());
      second_byte_ = true;
    } else {
      const bool followed_lbi = after_lbi_;
      after_lbi_ = false;
      execute(byte, followed_lbi);
      second_byte_ = false;
    }
    serial_cycle();
    watch_inputs();
    if (++timer_ == kTimerPeriod) {
      timer_ = 0;
      timer_overflowed_ = true;
    }
  }

  // ---- the MICROBUS ----
  void host_write(std::uint8_t value) {
    q_ = value;
    write_g(static_cast<std::uint8_t>(g_ & ~1));
  }
  [[nodiscard]] std::uint8_t host_read() const { return q_; }

  // ---- for debuggers and tests ----
  [[nodiscard]] std::uint16_t pc() const { return pc_; }
  [[nodiscard]] std::uint8_t a() const { return a_; }
  [[nodiscard]] std::uint8_t b() const { return b_; }
  [[nodiscard]] bool carry() const { return carry_; }
  [[nodiscard]] std::uint8_t g() const { return g_; }
  [[nodiscard]] std::uint8_t q() const { return q_; }
  [[nodiscard]] std::uint8_t sio() const { return sio_; }
  [[nodiscard]] std::uint8_t enable() const { return enable_; }
  [[nodiscard]] std::span<std::uint8_t, kRamSize> ram() { return ram_; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("cop420", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("stack", std::span(stack_));
      archive.sync("pc", pc_);
      archive.sync("a", a_);
      archive.sync("b", b_);
      archive.sync("carry", carry_);
      archive.sync("g", g_);
      archive.sync("q", q_);
      archive.sync("enable", enable_);
      archive.sync("sio", sio_);
      archive.sync("si_history", si_history_);
      archive.sync("serial_out", serial_out_);
      archive.sync("clock_enabled", clock_enabled_);
      archive.sync("timer", timer_);
      archive.sync("timer_overflowed", timer_overflowed_);
      archive.sync("edges", edges_);
      archive.sync_array("inputs", std::span(inputs_));
      archive.sync("skipping", skipping_);
      archive.sync("skip_after_interrupt", skip_after_interrupt_);
      archive.sync("after_lbi", after_lbi_);
      archive.sync("opcode", opcode_);
      archive.sync("second_byte", second_byte_);
      pc_ &= kPcMask;
      b_ &= kRamSize - 1;
    });
  }

  // What the instruction set says of an opcode, for the disassembler too.
  [[nodiscard]] static constexpr bool has_two_bytes(std::uint8_t opcode) {
    return opcode == 0x23 || opcode == 0x33 || (opcode & 0xF0) == 0x60;
  }

private:
  static constexpr std::uint16_t kPcMask = kRomSize - 1;
  static constexpr std::uint16_t kPageMask = 0x300; // JID and LQID stay within 256 bytes
  static constexpr std::uint16_t kInterruptAddress = 0x0FF;
  static constexpr std::uint16_t kSubroutinePage = 0x080;
  static constexpr std::uint8_t kInterruptInput = 0x02;
  static constexpr std::uint8_t kLqid = 0xBF;
  static constexpr std::uint8_t kJid = 0xFF;
  static constexpr int kTimerPeriod = 1024;

  [[nodiscard]] bool interrupt_waits() const {
    return (enable_ & kInterrupt) != 0 && (edges_ & kInterruptInput) != 0;
  }
  // The interrupt waits for a chain of jumps, calls and returns to end.
  [[nodiscard]] static constexpr bool changes_flow(std::uint8_t opcode) {
    return ((opcode & 0x80) != 0 && opcode != kLqid) || (opcode & 0xF0) == 0x60 || (opcode & 0xFE) == 0x48;
  }

  [[nodiscard]] std::uint8_t memory() const { return ram_[b_]; }
  void store(int value) { ram_[b_] = static_cast<std::uint8_t>(value & 0x0F); }
  void push() {
    stack_[2] = stack_[1];
    stack_[1] = stack_[0];
    stack_[0] = pc_;
  }
  void pop() {
    pc_ = stack_[0] & kPcMask;
    stack_[0] = stack_[1];
    stack_[1] = stack_[2];
  }
  void skip_if(bool condition) { skipping_ = skipping_ || condition; }
  void set_digit(int digit) { b_ = static_cast<std::uint8_t>((b_ & 0x30) | (digit & 0x0F)); }
  void flip_register(std::uint8_t opcode) { b_ = static_cast<std::uint8_t>(b_ ^ (opcode & 0x30)); }
  void add(int value, bool with_carry) {
    const int sum = a_ + value + (with_carry && carry_ ? 1 : 0);
    a_ = static_cast<std::uint8_t>(sum & 0x0F);
    skip_if(sum > 0x0F);
    if (with_carry) {
      carry_ = sum > 0x0F;
    }
  }
  void write_g(std::uint8_t value) {
    g_ = value;
    link_.write_g(value);
  }
  void write_d(std::uint8_t value) { link_.write_d(value); }

  void load_b(std::uint8_t value, bool followed_lbi) {
    // of several in a row only the first counts
    if (!followed_lbi) {
      b_ = value;
    }
    after_lbi_ = true;
  }

  void exchange(std::uint8_t opcode, int step) {
    const std::uint8_t old = memory();
    store(a_);
    a_ = old;
    const int digit = (b_ & 0x0F) + step;
    set_digit(digit);
    flip_register(opcode);
    skip_if(digit < 0 || digit > 0x0F);
  }

  void jump_in_page(std::uint8_t opcode) {
    const int page = pc_ >> 6;
    if (page == 2 || page == 3) {
      pc_ = static_cast<std::uint16_t>((pc_ & 0x380) | (opcode & 0x7F));
    } else if ((opcode & 0x40) != 0) {
      pc_ = static_cast<std::uint16_t>((pc_ & 0x3C0) | (opcode & 0x3F));
    } else { // JSRP
      push();
      pc_ = static_cast<std::uint16_t>(kSubroutinePage | (opcode & 0x3F));
    }
  }

  void execute(std::uint8_t byte, bool followed_lbi) {
    const std::uint8_t opcode = opcode_;
    if (opcode == kLqid) {
      q_ = byte;
      pop();
      return;
    }
    if (opcode == kJid) {
      pc_ = static_cast<std::uint16_t>((pc_ & kPageMask) | byte);
      return;
    }
    if ((opcode & 0x80) != 0) {
      jump_in_page(opcode);
      return;
    }
    switch (opcode >> 4) {
    case 5: // CAB, AISC
      if (opcode == 0x50) {
        set_digit(a_);
      } else {
        add(opcode & 0x0F, false);
      }
      return;
    case 6: // JMP, JSR
      if ((opcode & 0x08) != 0) {
        push();
      }
      pc_ = static_cast<std::uint16_t>(((opcode & 0x03) << 8) | byte);
      return;
    case 7: // STII
      store(opcode);
      set_digit((b_ & 0x0F) + 1);
      return;
    case 4:
      execute_4x(opcode);
      return;
    default:
      break;
    }
    if ((opcode & 0x08) != 0) {
      load_b(static_cast<std::uint8_t>((opcode & 0x30) | ((opcode + 1) & 0x0F)), followed_lbi);
      return;
    }
    switch (opcode & 0x07) {
    case 4: // XIS
      exchange(opcode, 1);
      return;
    case 5: // LD
      a_ = memory();
      flip_register(opcode);
      return;
    case 6: // X
      exchange(opcode, 0);
      return;
    case 7: // XDS
      exchange(opcode, -1);
      return;
    default:
      break;
    }
    switch (opcode) {
    case 0x00: // CLRA
      a_ = 0;
      break;
    case 0x01: // SKMBZ
      skip_if((memory() & 1) == 0);
      break;
    case 0x11:
      skip_if((memory() & 2) == 0);
      break;
    case 0x03:
      skip_if((memory() & 4) == 0);
      break;
    case 0x13:
      skip_if((memory() & 8) == 0);
      break;
    case 0x02: // XOR
      a_ = static_cast<std::uint8_t>(a_ ^ memory());
      break;
    case 0x10: // CASC
      a_ = static_cast<std::uint8_t>(a_ ^ 0x0F);
      add(memory(), true);
      break;
    case 0x12: { // XABR
      const auto old = static_cast<std::uint8_t>(b_ >> 4);
      b_ = static_cast<std::uint8_t>(((a_ & 0x03) << 4) | (b_ & 0x0F));
      a_ = old;
      break;
    }
    case 0x20: // SKC
      skip_if(carry_);
      break;
    case 0x21: // SKE
      skip_if(a_ == memory());
      break;
    case 0x22: // SC
      carry_ = true;
      break;
    case 0x23: // LDD, XAD
      execute_direct(byte);
      break;
    case 0x30: // ASC
      add(memory(), true);
      break;
    case 0x31: // ADD
      a_ = static_cast<std::uint8_t>((a_ + memory()) & 0x0F);
      break;
    case 0x32: // RC
      carry_ = false;
      break;
    case 0x33:
      execute_33(byte, followed_lbi);
      break;
    default:
      break;
    }
  }

  void execute_direct(std::uint8_t byte) {
    auto& cell = ram_[byte & (kRamSize - 1)];
    const std::uint8_t old = cell;
    if ((byte & 0x80) != 0) {
      cell = a_;
    }
    a_ = old;
  }

  void execute_4x(std::uint8_t opcode) {
    switch (opcode) {
    case 0x40: // COMP
      a_ = static_cast<std::uint8_t>(a_ ^ 0x0F);
      break;
    case 0x41: // SKT
      skip_if(timer_overflowed_);
      timer_overflowed_ = false;
      break;
    case 0x4C: // RMB
      store(memory() & ~1);
      break;
    case 0x45:
      store(memory() & ~2);
      break;
    case 0x42:
      store(memory() & ~4);
      break;
    case 0x43:
      store(memory() & ~8);
      break;
    case 0x4D: // SMB
      store(memory() | 1);
      break;
    case 0x47:
      store(memory() | 2);
      break;
    case 0x46:
      store(memory() | 4);
      break;
    case 0x4B:
      store(memory() | 8);
      break;
    case 0x48: // RET, which also brings back a skip an interrupt put off
      pop();
      skip_if(skip_after_interrupt_);
      skip_after_interrupt_ = false;
      break;
    case 0x49: // RETSK
      pop();
      skip_if(true);
      break;
    case 0x4A: // ADT
      a_ = static_cast<std::uint8_t>((a_ + 10) & 0x0F);
      break;
    case 0x4E: // CBA
      a_ = b_ & 0x0F;
      break;
    case 0x4F: { // XAS
      const std::uint8_t old = sio_;
      sio_ = a_;
      a_ = old;
      clock_enabled_ = carry_;
      break;
    }
    default: // 0x44, NOP
      break;
    }
  }

  void execute_33(std::uint8_t byte, bool followed_lbi) {
    if ((byte & 0x80) != 0) {
      load_b(byte & (kRamSize - 1), followed_lbi);
      return;
    }
    switch (byte & 0xF0) {
    case 0x50: // OGI
      write_g(byte & 0x0F);
      return;
    case 0x60: // LEI
      enable_ = byte & 0x0F;
      return;
    default:
      break;
    }
    switch (byte) {
    case 0x01: // SKGBZ
      skip_if((link_.read_g() & 1) == 0);
      break;
    case 0x11:
      skip_if((link_.read_g() & 2) == 0);
      break;
    case 0x03:
      skip_if((link_.read_g() & 4) == 0);
      break;
    case 0x13:
      skip_if((link_.read_g() & 8) == 0);
      break;
    case 0x21: // SKGZ
      skip_if((link_.read_g() & 0x0F) == 0);
      break;
    case 0x28: // ININ
      a_ = link_.read_in() & 0x0F;
      break;
    case 0x29: // INIL
      a_ = edges_ & 0x09;
      edges_ = 0;
      break;
    case 0x2A: // ING
      a_ = link_.read_g() & 0x0F;
      break;
    case 0x2C: // CQMA
      store(q_ >> 4);
      a_ = q_ & 0x0F;
      break;
    case 0x2E: { // INL
      const std::uint8_t value = link_.read_l();
      store(value >> 4);
      a_ = value & 0x0F;
      break;
    }
    case 0x3A: // OMG
      write_g(memory());
      break;
    case 0x3C: // CAMQ
      q_ = static_cast<std::uint8_t>((a_ << 4) | memory());
      break;
    case 0x3E: // OBD
      write_d(b_ & 0x0F);
      break;
    default:
      break;
    }
  }

  void serial_cycle() {
    const bool out = (enable_ & kSerialOut) != 0;
    if ((enable_ & kCounter) != 0) {
      serial_out_ = out;
      // a pulse has to hold each level for two cycles
      si_history_ = static_cast<std::uint8_t>(((si_history_ << 1) | (link_.read_si() ? 1 : 0)) & 0x0F);
      if (si_history_ == 0x0C) {
        sio_ = static_cast<std::uint8_t>((sio_ - 1) & 0x0F);
      }
    } else {
      serial_out_ = out && (sio_ & 0x08) != 0;
      sio_ = static_cast<std::uint8_t>(((sio_ << 1) | (link_.read_si() ? 1 : 0)) & 0x0F);
    }
  }

  // The latches on the IN pins: a falling edge, low for two cycles.
  void watch_inputs() {
    const std::uint8_t now = link_.read_in();
    edges_ = static_cast<std::uint8_t>(edges_ | (inputs_[1] & ~inputs_[0] & ~now & 0x0F));
    inputs_[1] = inputs_[0];
    inputs_[0] = now;
  }

  Link& link_;
  std::span<const std::uint8_t, kRomSize> rom_;
  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint16_t, 3> stack_{};
  std::uint16_t pc_ = 0;
  std::uint8_t a_ = 0;
  std::uint8_t b_ = 0; // a register in the upper two bits, a digit in the lower four
  bool carry_ = false;
  std::uint8_t g_ = 0;
  std::uint8_t q_ = 0;
  std::uint8_t enable_ = 0;
  std::uint8_t sio_ = 0;
  std::uint8_t si_history_ = 0;
  bool serial_out_ = false;
  bool clock_enabled_ = false;
  int timer_ = 0;
  bool timer_overflowed_ = false;
  std::uint8_t edges_ = 0;
  std::array<std::uint8_t, 2> inputs_{};
  bool skipping_ = false;
  bool skip_after_interrupt_ = false;
  bool after_lbi_ = false;
  std::uint8_t opcode_ = 0;
  bool second_byte_ = false;
};

} // namespace vitrine::devices
