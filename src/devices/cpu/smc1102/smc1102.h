// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/devices/cpu/tms1000/smc1102.cpp, smc1102.h (what the chip adds to a TMS1100, its
// timing and its table of micro-instructions) Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.
// A processor of its own that runs whole instructions.

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace vitrine::devices {

// Suwa Seikosha's SMC1102 and SMC1112 (README.md): the instructions of a TMS1100, but calls four deep, an interrupt
// from a line or from a timer, and a display of 32 by 4 segments that is driven from a memory of its own.
//
// The link has:
//   std::uint8_t read_k();                          // K1 to K8
//   void write_r(std::uint8_t lines);               // R0 to R7
//   void instruction_start(std::uint16_t address);  // for a debugger
template <class Link>
class Smc1102 {
public:
  static constexpr std::size_t kRomSize = 0x800;
  static constexpr std::size_t kRamSize = 128;
  static constexpr int kClocks = 4; // in every instruction

  Smc1102(Link& link, std::span<const std::uint8_t> rom) : link_(link) {
    std::copy_n(rom.begin(), std::min(rom.size(), kRomSize), rom_.begin());
  }

  void power_on() {
    ram_.fill(0);
    display_.fill(0);
    shifter_ = 0;
    accumulator_ = x_ = y_ = 0;
    divider_ = 0;
    timer_ = timer_start_ = 0;
    returns_.fill(0);
    stack_pointer_ = 0;
    saved_ = {};
    reset();
  }
  void reset() {
    page_ = page_buffer_ = 0x0F;
    chapter_ = chapter_buffer_ = 0;
    counter_ = 0;
    status_ = false;
    last_ = 0;
    interrupts_ = false;
    choice_ = 0;
    timeout_ = false;
    lines_ = 0;
    link_.write_r(0);
  }

  // One instruction, or the start of an interrupt, which takes as long.
  void step() {
    count_time();
    if (last_ == kReturnFromInterrupt) {
      restore();
    }
    if (last_ != kEnableInterrupts) { // it lets one more instruction through
      const bool asked = (choice_ & kByTimer) != 0 ? timeout_ : line_;
      timeout_ = false;
      if (interrupts_ && asked) {
        interrupt();
        return;
      }
    }
    const std::uint16_t address = next_address();
    link_.instruction_start(address);
    last_ = rom_[address];
    counter_ = following(counter_);
    execute(last_);
  }

  // The line that interrupts, which is looked at before each instruction.
  void set_interrupt_line(bool high) { line_ = high; }
  // The 32 segments on one of the four commons.
  [[nodiscard]] std::uint32_t segments(std::size_t common) const { return display_[common & 3]; }

  [[nodiscard]] std::uint16_t next_address() const {
    return static_cast<std::uint16_t>(chapter_ << 10 | page_ << 6 | counter_);
  }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::uint8_t accumulator() const { return accumulator_; }
  [[nodiscard]] std::uint8_t x() const { return x_; }
  [[nodiscard]] std::uint8_t y() const { return y_; }
  [[nodiscard]] bool status() const { return status_; }
  [[nodiscard]] std::uint8_t r_lines() const { return lines_; }

  // The program counter passes through a page like a shift register, as on a TMS1000.
  [[nodiscard]] static constexpr std::uint8_t following(std::uint8_t counter) {
    const bool alike = (counter >> 5 & 1) == (counter >> 4 & 1);
    const bool in = counter == 0x1F || (alike && counter != 0x3F);
    return static_cast<std::uint8_t>((counter << 1 | (in ? 1 : 0)) & 0x3F);
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("smc1102", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("display", std::span(display_));
      archive.sync("shifter", shifter_);
      archive.sync("a", accumulator_);
      archive.sync("x", x_);
      archive.sync("y", y_);
      archive.sync("status", status_);
      archive.sync("page", page_);
      archive.sync("page_buffer", page_buffer_);
      archive.sync("chapter", chapter_);
      archive.sync("chapter_buffer", chapter_buffer_);
      archive.sync("counter", counter_);
      archive.sync_array("returns", std::span(returns_));
      archive.sync("stack_pointer", stack_pointer_);
      archive.sync("last", last_);
      archive.sync("lines", lines_);
      archive.sync("line", line_);
      archive.sync("interrupts", interrupts_);
      archive.sync("choice", choice_);
      archive.sync("divider", divider_);
      archive.sync("timer", timer_);
      archive.sync("timer_start", timer_start_);
      archive.sync("timeout", timeout_);
      archive.sync("saved_page", saved_.page_buffer);
      archive.sync("saved_chapter", saved_.chapter_buffer);
      archive.sync("saved_x", saved_.x);
      archive.sync("saved_y", saved_.y);
      archive.sync("saved_status", saved_.status);
    });
    x_ &= 7;
    y_ &= 0x0F;
    page_ &= 0x0F;
    chapter_ &= 1;
    counter_ &= 0x3F;
    stack_pointer_ &= 3;
  }

private:
  static constexpr std::uint8_t kEnableInterrupts = 0x74;
  static constexpr std::uint8_t kReturnFromInterrupt = 0x76;
  static constexpr unsigned kNibble = 0x0F;
  static constexpr std::uint8_t kFastTimer = 1; // the two bits of SELIN
  static constexpr std::uint8_t kByTimer = 2;

  // What an interrupt puts aside, beside the return.
  struct Saved {
    std::uint8_t page_buffer = 0;
    std::uint8_t chapter_buffer = 0;
    std::uint8_t x = 0;
    std::uint8_t y = 0;
    bool status = false;
  };

  // The constants in the opcodes are written with their bits the other way round.
  [[nodiscard]] static constexpr std::uint8_t turned(unsigned value, int bits) {
    unsigned result = 0;
    for (int bit = 0; bit < bits; ++bit) {
      result |= (value >> bit & 1) << (bits - 1 - bit);
    }
    return static_cast<std::uint8_t>(result);
  }

  void count_time() {
    constexpr unsigned kDivider = 0x1FFF;
    constexpr unsigned kFast = 0x1FF;
    const unsigned mask = (choice_ & kFastTimer) != 0 ? kFast : kDivider;
    divider_ = static_cast<std::uint16_t>((divider_ + kClocks) & kDivider);
    if ((divider_ & mask) != 0) {
      return;
    }
    timer_ = static_cast<std::uint8_t>((timer_ - 1) & kNibble);
    if (timer_ == 0) {
      timer_ = timer_start_;
      timeout_ = true;
    }
  }

  void interrupt() {
    constexpr std::uint8_t kPage = 0x0E;
    saved_ = {page_buffer_, chapter_buffer_, x_, y_, status_};
    page_buffer_ = kPage;
    chapter_buffer_ = 0;
    interrupts_ = false;
    last_ = 0xC0;
    status_ = true;
    call(0);
  }
  void restore() {
    page_buffer_ = saved_.page_buffer;
    chapter_buffer_ = saved_.chapter_buffer;
    x_ = saved_.x;
    y_ = saved_.y;
    status_ = saved_.status;
  }

  void go(std::uint8_t to) {
    page_ = page_buffer_;
    chapter_ = chapter_buffer_;
    counter_ = to & 0x3F;
  }
  void call(std::uint8_t to) {
    returns_[stack_pointer_] = next_address();
    stack_pointer_ = (stack_pointer_ + 1) & 3;
    go(to);
  }
  void return_from_call() {
    stack_pointer_ = (stack_pointer_ + 3) & 3;
    const std::uint16_t to = returns_[stack_pointer_];
    counter_ = to & 0x3F;
    page_ = page_buffer_ = static_cast<std::uint8_t>(to >> 6 & kNibble);
    chapter_ = static_cast<std::uint8_t>(to >> 10 & 1); // its buffer keeps what it has
  }

  [[nodiscard]] std::uint8_t& cell() { return ram_[static_cast<std::size_t>(x_ << 4 | y_)]; }
  // Four bits of a sum, whose carry goes to the status.
  [[nodiscard]] std::uint8_t sum(unsigned value) {
    status_ = value > kNibble;
    return static_cast<std::uint8_t>(value & kNibble);
  }
  void put_line(bool high) {
    const auto line = static_cast<std::uint8_t>(y_ < 8 ? 1u << y_ : 0u);
    lines_ = static_cast<std::uint8_t>(high ? lines_ | line : lines_ & ~line);
    link_.write_r(lines_);
  }

  void execute(std::uint8_t opcode) {
    const bool taken = status_;
    status_ = true; // unless the instruction says otherwise
    if (opcode >= 0x80) {
      if (taken) {
        if (opcode >= 0xC0) {
          call(opcode);
        } else {
          go(opcode);
        }
      }
      return;
    }
    const std::uint8_t constant = turned(opcode & kNibble, 4);
    switch (opcode >> 4) {
    case 0x0:
      execute_low(opcode);
      break;
    case 0x1: // LDP
      page_buffer_ = constant;
      break;
    case 0x2:
      execute_transfer(opcode);
      break;
    case 0x3:
      execute_bits(opcode);
      break;
    case 0x4: // TCY
      y_ = constant;
      break;
    case 0x5: // YNEC
      status_ = y_ != constant;
      break;
    case 0x6: // TCMIY
      cell() = constant;
      y_ = static_cast<std::uint8_t>((y_ + 1) & kNibble);
      break;
    default:
      execute_high(opcode, constant);
      break;
    }
  }
  void execute_low(std::uint8_t opcode) {
    constexpr std::uint8_t kHighFiles = 4;
    switch (opcode) {
    case 0x00: // MNEA
      status_ = cell() != accumulator_;
      break;
    case 0x01: // ALEM
      status_ = accumulator_ <= cell();
      break;
    case 0x02: // YNEA
      status_ = y_ != accumulator_;
      break;
    case 0x03: // XMA
      std::swap(accumulator_, cell());
      break;
    case 0x04: // DYN
      y_ = sum(y_ + kNibble);
      break;
    case 0x05: // IYC
      y_ = sum(y_ + 1u);
      break;
    case 0x06: // AMAAC
      accumulator_ = sum(static_cast<unsigned>(accumulator_) + cell());
      break;
    case 0x07: // DMAN
      accumulator_ = sum(cell() + kNibble);
      break;
    case 0x08: // TKA
      accumulator_ = static_cast<std::uint8_t>(link_.read_k() & kNibble);
      break;
    case 0x09: // COMX
      x_ ^= kHighFiles;
      break;
    case 0x0A: // TASR
      shifter_ = shifter_ << 4 | accumulator_;
      break;
    case 0x0B: // COMC
      chapter_buffer_ ^= 1;
      break;
    case 0x0C: // RSTR
      put_line(false);
      break;
    case 0x0D: // SETR
      put_line(true);
      break;
    case 0x0E: // KNEZ
      status_ = (link_.read_k() & kNibble) != 0;
      break;
    default: // RETN
      return_from_call();
      break;
    }
  }
  void execute_transfer(std::uint8_t opcode) {
    switch (opcode) {
    case 0x20: // TAY
      y_ = accumulator_;
      break;
    case 0x21: // TMA
      accumulator_ = cell();
      break;
    case 0x22: // TMY
      y_ = cell();
      break;
    case 0x23: // TYA
      accumulator_ = y_;
      break;
    case 0x24: // TAMDYN
      cell() = accumulator_;
      y_ = sum(y_ + kNibble);
      break;
    case 0x25: // TAMIYC
      cell() = accumulator_;
      y_ = sum(y_ + 1u);
      break;
    case 0x26: // TAMZA
      cell() = accumulator_;
      accumulator_ = 0;
      break;
    case 0x27: // TAM
      cell() = accumulator_;
      break;
    default: // LDX
      x_ = turned(opcode & 7, 3);
      break;
    }
  }
  void execute_bits(std::uint8_t opcode) {
    const auto bit = static_cast<std::uint8_t>(1u << turned(opcode & 3, 2));
    switch (opcode) {
    case 0x3C: // SAMAN
      accumulator_ = sum(cell() + (~unsigned{accumulator_} & kNibble) + 1);
      break;
    case 0x3D: // CPAIZ
      accumulator_ = sum((~unsigned{accumulator_} & kNibble) + 1);
      break;
    case 0x3E: // IMAC
      accumulator_ = sum(cell() + 1u);
      break;
    case 0x3F: // MNEZ
      status_ = cell() != 0;
      break;
    default:
      if (opcode < 0x34) { // SBIT
        cell() = static_cast<std::uint8_t>(cell() | bit);
      } else if (opcode < 0x38) { // RBIT
        cell() = static_cast<std::uint8_t>(cell() & ~bit);
      } else { // TBIT1
        status_ = (cell() & bit) != 0;
      }
      break;
    }
  }
  void execute_high(std::uint8_t opcode, std::uint8_t constant) {
    switch (opcode) {
    case 0x71: // HALT: nobody has seen a program use it
      break;
    case 0x72: // TSG
    case 0x73:
    case 0x7C:
    case 0x7D:
      display_[opcode & 3u] = shifter_;
      break;
    case kEnableInterrupts:
      interrupts_ = true;
      break;
    case 0x75: // INTDIS
      interrupts_ = false;
      break;
    case kReturnFromInterrupt:
      return_from_call();
      break;
    case 0x78: // SELIN
      choice_ = accumulator_ & 3;
      break;
    case 0x7B: // TMSET
      timer_start_ = accumulator_;
      break;
    case 0x7F: // CLA
      accumulator_ = 0;
      break;
    default: // AC1AC
      accumulator_ = sum(accumulator_ + constant + 1u);
      break;
    }
  }

  Link& link_;
  std::array<std::uint8_t, kRomSize> rom_{};
  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint32_t, 4> display_{}; // a word for each common
  std::uint32_t shifter_ = 0;              // the way there
  std::uint8_t accumulator_ = 0;
  std::uint8_t x_ = 0;
  std::uint8_t y_ = 0;
  bool status_ = false;
  std::uint8_t page_ = 0x0F;
  std::uint8_t page_buffer_ = 0x0F;
  std::uint8_t chapter_ = 0;
  std::uint8_t chapter_buffer_ = 0;
  std::uint8_t counter_ = 0;
  std::array<std::uint16_t, 4> returns_{};
  std::uint8_t stack_pointer_ = 0;
  std::uint8_t last_ = 0; // the opcode that ran last
  std::uint8_t lines_ = 0;
  bool line_ = false;
  bool interrupts_ = false;
  std::uint8_t choice_ = 0;
  std::uint16_t divider_ = 0;
  std::uint8_t timer_ = 0;
  std::uint8_t timer_start_ = 0;
  bool timeout_ = false;
  Saved saved_;
};

} // namespace vitrine::devices
