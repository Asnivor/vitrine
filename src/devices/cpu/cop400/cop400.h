// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) Curt Coder
// Derived from: MAME src/devices/cpu/cop400/cop400.cpp and cop400op.hxx, BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <utility>

namespace vitrine::devices {

// National Semiconductor's COP420 and COP421 microcontrollers: four bits wide, with 1 KB of ROM and 64 nibbles of
// RAM. (The COP421 is the COP420 in a smaller package, without the four IN lines; a machine with a COP421 leaves
// them low.) See README.md.
//
// step() runs one instruction cycle: a byte of an instruction, since every instruction takes as many cycles as it has
// bytes, but for JID and LQID, which take two.
//
// Link is the machine's wiring, called directly:
//   std::uint8_t g_in();                // the G lines as the outside drives them (the chip's own latch is added here)
//   std::uint8_t l_in();                // the L lines, as INL sees them
//   std::uint8_t in_in();               // the IN lines
//   bool si();                          // the serial input
//   void d_out(std::uint8_t value);     // the D latch was written
//   void g_out(std::uint8_t value);     // the G latch was written
// The L outputs, SO and SK are read back from l_out(), l_enabled(), so() and sk() after a step.
template <class Link>
class Cop420 {
public:
  static constexpr std::size_t kRomBytes = 1024;
  static constexpr std::size_t kRamNibbles = 64;

  explicit Cop420(Link link) : link_(link) {}

  void set_rom(std::span<const std::uint8_t> rom) { rom_ = rom; }

  // The RESET line. RAM keeps what it had.
  void reset() {
    pc_ = 0;
    a_ = 0;
    b_ = 0;
    carry_ = false;
    enable_ = 0;
    skl_ = true;
    sk_ = false;
    so_ = false;
    timer_ = 0;
    timer_carry_ = true;
    skip_ = false;
    last_skip_ = false;
    lbi_run_ = 0;
    second_byte_ = false;
    write_g(0);
    link_.d_out(0);
  }

  void step() {
    const std::uint8_t operand = rom_[pc_];
    pc_ = (pc_ + 1) & kPcMask;
    if (!second_byte_) {
      opcode_ = operand;
    }
    if (!second_byte_ && interrupt_due()) {
      take_interrupt();
    } else if (!second_byte_ && is_two_bytes(opcode_)) {
      second_byte_ = true;
    } else if (skip_) {
      skip_ = false;
      second_byte_ = false;
    } else if (!second_byte_ && (opcode_ == kJid || opcode_ == kLqid)) {
      // both jump to the byte that A and RAM point at, and LQID comes back
      if (opcode_ == kLqid) {
        push(pc_);
      }
      pc_ = static_cast<std::uint16_t>((pc_ & 0x700) | (a_ << 4) | ram_[b_]) & kPcMask;
      second_byte_ = true;
    } else {
      execute(operand);
      if (lbi_run_ > 0) {
        --lbi_run_;
      }
      second_byte_ = false;
    }
    serial_tick();
    latch_inputs();
    timer_ = static_cast<std::uint16_t>((timer_ + 1) % kTimerPeriod);
    if (timer_ == 0) {
      timer_carry_ = true;
    }
  }

  // The L latch (Q), and whether it drives the lines.
  [[nodiscard]] std::uint8_t l_out() const { return q_; }
  [[nodiscard]] bool l_enabled() const { return (enable_ & 4) != 0; }
  [[nodiscard]] bool so() const { return so_; }
  // As a shift clock (EN0 clear, SKL set) it pulses once a cycle, and this is its level at the end of one.
  [[nodiscard]] bool sk() const { return sk_; }

  // ---- inspection ----
  [[nodiscard]] std::uint16_t pc() const { return pc_; }
  [[nodiscard]] std::uint8_t a() const { return a_; }
  [[nodiscard]] std::uint8_t b() const { return b_; }
  [[nodiscard]] bool carry() const { return carry_; }
  [[nodiscard]] std::span<std::uint8_t, kRamNibbles> ram() { return ram_; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("Cop420", 1, [&] {
      archive.sync("PC", pc_);
      archive.sync("A", a_);
      archive.sync("B", b_);
      archive.sync("Carry", carry_);
      archive.sync("G", g_);
      archive.sync("Q", q_);
      archive.sync("Enable", enable_);
      archive.sync("SIO", sio_);
      archive.sync("SKL", skl_);
      archive.sync("SK", sk_);
      archive.sync("SO", so_);
      archive.sync("SI", si_history_);
      archive.sync("Latches", input_latches_);
      archive.sync_array("Inputs", std::span(input_history_));
      archive.sync_array("Stack", std::span(stack_));
      archive.sync("Timer", timer_);
      archive.sync("TimerCarry", timer_carry_);
      archive.sync("Skip", skip_);
      archive.sync("LastSkip", last_skip_);
      archive.sync("LbiRun", lbi_run_);
      archive.sync("SecondByte", second_byte_);
      archive.sync("Opcode", opcode_);
      archive.sync_array("RAM", std::span(ram_));
    });
  }

private:
  static constexpr std::uint16_t kPcMask = kRomBytes - 1;
  static constexpr std::uint16_t kTimerPeriod = 1024;
  static constexpr std::uint8_t kJid = 0xff;
  static constexpr std::uint8_t kLqid = 0xbf;
  static constexpr std::uint16_t kInterruptEntry = 0x0ff;

  static bool is_two_bytes(std::uint8_t opcode) {
    return opcode == 0x23 || opcode == 0x33 || (opcode & 0xf4) == 0x60;
  }
  static bool is_transfer(std::uint8_t opcode) {
    return (opcode >= 0x80 && opcode != kLqid) || (opcode & 0xf4) == 0x60 || opcode == 0x48 || opcode == 0x49;
  }

  void push(std::uint16_t address) {
    stack_[2] = stack_[1];
    stack_[1] = stack_[0];
    stack_[0] = address;
  }
  void pop() {
    pc_ = stack_[0];
    stack_[0] = stack_[1];
    stack_[1] = stack_[2];
  }

  // EN1 lets IN1 interrupt, between instructions that don't jump.
  [[nodiscard]] bool interrupt_due() const {
    return (enable_ & 2) != 0 && (input_latches_ & 2) != 0 && !is_transfer(opcode_) && lbi_run_ == 0;
  }
  void take_interrupt() {
    input_latches_ &= static_cast<std::uint8_t>(~2);
    last_skip_ = skip_;
    skip_ = false;
    push((pc_ - 1) & kPcMask);  // the instruction just fetched runs after it
    pc_ = kInterruptEntry;
    enable_ &= static_cast<std::uint8_t>(~2);
  }

  void update_sk() { sk_ = (enable_ & 1) != 0 && skl_; }
  void write_g(std::uint8_t value) {
    g_ = value;
    link_.g_out(value);
  }
  [[nodiscard]] std::uint8_t read_g() { return static_cast<std::uint8_t>(link_.g_in() & g_ & 15); }

  // SIO is a counter of falling edges on SI while EN0 is set, and a shift register while it is clear.
  void serial_tick() {
    const bool si = link_.si();
    if ((enable_ & 1) != 0) {
      so_ = (enable_ & 8) != 0;
      si_history_ = static_cast<std::uint8_t>(((si_history_ << 1) | (si ? 1 : 0)) & 15);
      if (si_history_ == 0b1100) {
        sio_ = (sio_ - 1) & 15;
      }
      return;
    }
    so_ = (enable_ & 8) != 0 && (sio_ & 8) != 0;
    sio_ = static_cast<std::uint8_t>(((sio_ << 1) | (si ? 1 : 0)) & 15);
    sk_ = skl_;
  }
  void latch_inputs() {
    const std::uint8_t in = link_.in_in();
    for (std::size_t line = 0; line < input_history_.size(); ++line) {
      std::uint8_t& history = input_history_[line];
      history = static_cast<std::uint8_t>(((history << 1) | ((in >> line) & 1)) & 7);
      if (history == 0b100) {
        input_latches_ |= static_cast<std::uint8_t>(1 << line);
      }
    }
  }

  void add_with_carry(int value) {
    const int sum = value + ram_[b_] + (carry_ ? 1 : 0);
    carry_ = sum > 15;
    skip_ = carry_;
    a_ = static_cast<std::uint8_t>(sum & 15);
  }
  void exchange(int step_digit) {
    const std::uint8_t row_flip = opcode_ & 0x30;
    std::swap(a_, ram_[b_]);
    const auto digit = static_cast<std::uint8_t>((b_ + step_digit) & 15);
    b_ = static_cast<std::uint8_t>((b_ & 0x30) | digit) ^ row_flip;
    skip_ = (step_digit > 0 && digit == 0) || (step_digit < 0 && digit == 15);
  }
  void set_bit(int bit) { ram_[b_] |= static_cast<std::uint8_t>(1 << bit); }
  void clear_bit(int bit) { ram_[b_] &= static_cast<std::uint8_t>(~(1 << bit)); }
  void skip_if_clear(std::uint8_t value, int bit) { skip_ = ((value >> bit) & 1) == 0; }

  // Only the first LBI of a run counts.
  void load_b(std::uint8_t address) {
    ++lbi_run_;
    if (lbi_run_ > 1) {
      return;
    }
    ++lbi_run_;
    b_ = address & 0x3f;
  }

  void jump_in_page() {
    const int page = pc_ >> 6;
    if (page == 2 || page == 3) {
      pc_ = static_cast<std::uint16_t>((pc_ & 0x780) | (opcode_ & 0x7f));
    } else if ((opcode_ & 0xc0) == 0xc0) {
      pc_ = static_cast<std::uint16_t>((pc_ & 0x7c0) | (opcode_ & 0x3f));
    } else {
      push(pc_);  // JSRP
      pc_ = static_cast<std::uint16_t>(0x80 | (opcode_ & 0x3f));
    }
  }

  void execute(std::uint8_t operand) {
    if (opcode_ == kJid) {
      pc_ = static_cast<std::uint16_t>((pc_ & 0x700) | operand);
      return;
    }
    if (opcode_ == kLqid) {
      q_ = operand;
      pop();
      return;
    }
    if (opcode_ >= 0x80) {
      jump_in_page();
      return;
    }
    if (opcode_ >= 0x70) {  // STII
      ram_[b_] = opcode_ & 15;
      b_ = static_cast<std::uint8_t>((b_ & 0x30) | ((b_ + 1) & 15));
      return;
    }
    if (opcode_ >= 0x60) {  // JMP, JSR
      if ((opcode_ & 0xf4) != 0x60) {
        return;
      }
      if ((opcode_ & 8) != 0) {
        push(pc_);
      }
      pc_ = static_cast<std::uint16_t>(((opcode_ & 3) << 8) | operand);
      return;
    }
    if (opcode_ > 0x50) {  // AISC
      const int sum = a_ + (opcode_ & 15);
      skip_ = sum > 15;
      a_ = static_cast<std::uint8_t>(sum & 15);
      return;
    }
    if (opcode_ < 0x40 && (opcode_ & 8) != 0) {  // LBI, of a digit stored less one
      load_b(static_cast<std::uint8_t>((opcode_ & 0x30) | ((opcode_ + 1) & 15)));
      return;
    }
    switch (opcode_) {
    case 0x00: a_ = 0; break;
    case 0x01: skip_if_clear(ram_[b_], 0); break;
    case 0x02: a_ ^= ram_[b_]; break;
    case 0x03: skip_if_clear(ram_[b_], 2); break;
    case 0x10: add_with_carry(a_ ^ 15); break;
    case 0x11: skip_if_clear(ram_[b_], 1); break;
    case 0x12: {  // XABR
      const auto row = static_cast<std::uint8_t>(a_ & 3);
      a_ = b_ >> 4;
      b_ = static_cast<std::uint8_t>((row << 4) | (b_ & 15));
      break;
    }
    case 0x13: skip_if_clear(ram_[b_], 3); break;
    case 0x20: skip_ = carry_; break;
    case 0x21: skip_ = a_ == ram_[b_]; break;
    case 0x22: carry_ = true; break;
    case 0x23:
      if ((operand & 0x40) == 0) {
        if ((operand & 0x80) != 0) {
          std::swap(a_, ram_[operand & 0x3f]);
        } else {
          a_ = ram_[operand & 0x3f];
        }
      }
      break;
    case 0x30: add_with_carry(a_); break;
    case 0x31: a_ = (a_ + ram_[b_]) & 15; break;
    case 0x32: carry_ = false; break;
    case 0x33: execute_33(operand); break;
    case 0x04: case 0x14: case 0x24: case 0x34: exchange(1); break;
    case 0x05: case 0x15: case 0x25: case 0x35:
      a_ = ram_[b_];
      b_ ^= opcode_ & 0x30;
      break;
    case 0x06: case 0x16: case 0x26: case 0x36: exchange(0); break;
    case 0x07: case 0x17: case 0x27: case 0x37: exchange(-1); break;
    case 0x40: a_ ^= 15; break;
    case 0x41:
      skip_ = timer_carry_;
      timer_carry_ = false;
      break;
    case 0x42: clear_bit(2); break;
    case 0x43: clear_bit(3); break;
    case 0x45: clear_bit(1); break;
    case 0x46: set_bit(2); break;
    case 0x47: set_bit(1); break;
    case 0x48:  // RET, which also ends an interrupt
      pop();
      skip_ = last_skip_;
      last_skip_ = false;
      break;
    case 0x49:
      pop();
      skip_ = true;
      break;
    case 0x4a: a_ = (a_ + 10) & 15; break;
    case 0x4b: set_bit(3); break;
    case 0x4c: clear_bit(0); break;
    case 0x4d: set_bit(0); break;
    case 0x4e: a_ = b_ & 15; break;
    case 0x4f:  // XAS
      std::swap(a_, sio_);
      skl_ = carry_;
      update_sk();
      break;
    case 0x50: b_ = static_cast<std::uint8_t>((b_ & 0x30) | a_); break;
    default: break;
    }
  }

  void execute_33(std::uint8_t operand) {
    if (operand >= 0x80) {
      if (operand < 0xc0) {
        load_b(operand & 0x3f);
      }
      return;
    }
    if ((operand & 0xf0) == 0x50) {
      write_g(operand & 15);
      return;
    }
    if ((operand & 0xf0) == 0x60) {
      enable_ = operand & 15;
      update_sk();
      return;
    }
    switch (operand) {
    case 0x01: skip_if_clear(read_g(), 0); break;
    case 0x03: skip_if_clear(read_g(), 2); break;
    case 0x11: skip_if_clear(read_g(), 1); break;
    case 0x13: skip_if_clear(read_g(), 3); break;
    case 0x21: skip_ = read_g() == 0; break;
    case 0x28: a_ = link_.in_in() & 15; break;
    case 0x29:
      a_ = input_latches_ & 9;
      input_latches_ = 0;
      break;
    case 0x2a: a_ = read_g(); break;
    case 0x2c:
      ram_[b_] = q_ >> 4;
      a_ = q_ & 15;
      break;
    case 0x2e: {
      const std::uint8_t lines = link_.l_in();
      ram_[b_] = lines >> 4;
      a_ = lines & 15;
      break;
    }
    case 0x3a: write_g(ram_[b_]); break;
    case 0x3c: q_ = static_cast<std::uint8_t>((a_ << 4) | ram_[b_]); break;
    case 0x3e: link_.d_out(b_ & 15); break;
    default: break;
    }
  }

  Link link_;
  std::span<const std::uint8_t> rom_;
  std::array<std::uint8_t, kRamNibbles> ram_{};
  std::uint16_t pc_ = 0;
  std::uint8_t a_ = 0;
  std::uint8_t b_ = 0;
  bool carry_ = false;
  std::uint8_t g_ = 0;
  std::uint8_t q_ = 0;
  std::uint8_t enable_ = 0;
  std::uint8_t sio_ = 0;
  bool skl_ = true;
  bool sk_ = false;
  bool so_ = false;
  std::uint8_t si_history_ = 0;
  std::uint8_t input_latches_ = 0;
  std::array<std::uint8_t, 4> input_history_{};
  std::array<std::uint16_t, 3> stack_{};
  std::uint16_t timer_ = 0;
  bool timer_carry_ = true;
  bool skip_ = false;
  bool last_skip_ = false;
  std::uint8_t lbi_run_ = 0;
  bool second_byte_ = false;
  std::uint8_t opcode_ = 0;
};

} // namespace vitrine::devices
