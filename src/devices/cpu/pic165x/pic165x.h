// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Tony La Porta
// Derived from: MAME @ db241df3f0 src/devices/cpu/pic16c5x/pic16c5x.cpp (BSD-3-Clause)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Rewritten for Vitrine as a template on the
// machine, for General Instrument's NMOS members alone.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

enum class Pic165xModel {
  Pic1650, // four ports of eight pins, each both ways
  Pic1655, // A: four inputs; B: eight outputs; C: eight pins, both ways
};

// General Instrument's PIC1650 and PIC1655, the 8-bit controllers of 1977 that Microchip's PICs come from: 512 words
// of 12 bits, 32 registers with the ports among them, a two-level stack, and a counter of the edges on a pin, RTCC.
//
// The machine gives:
//
//   std::uint8_t port_in(int port);              // what the board puts on port A to D (0 to 3); 1 without a wire
//   void port_out(int port, std::uint8_t value);
//   void instruction(std::uint16_t pc);          // before each, for debugging
template <class Link>
class Pic165x {
public:
  static constexpr std::size_t kRomBytes = 0x400; // two for a word, the low one first
  static constexpr std::size_t kRegisters = 0x20;

  Pic165x(Link link, Pic165xModel model) : link_(link), model_(model) {}

  // `rom` has kRomBytes and has to outlive this.
  void set_rom(std::span<const std::uint8_t> rom) { rom_ = rom; }

  // The MCLR pin. It lets every output go, and leaves the registers as they were.
  void reset() {
    pc_ = kPcMask; // the last word, which jumps to where the program starts
    counter_held_ = 0;
    edges_ = 0;
    ports_.fill(0xFF);
    for (int port = has_port_a_latch() ? 0 : 1; port < port_count(); ++port) {
      link_.port_out(port, 0xFF);
    }
  }

  // The RTCC pin: a falling edge counts.
  void rtcc(bool level) {
    if (rtcc_ && !level) {
      ++edges_;
    }
    rtcc_ = level;
  }

  // One instruction. Returns its cycles, which are four clocks each. Where the board ties RTCC to CLKOUT, each of those
  // cycles has an edge.
  int step(bool counts_cycles) {
    link_.instruction(pc_);
    const std::uint16_t opcode = word(pc_);
    pc_ = static_cast<std::uint16_t>((pc_ + 1) & kPcMask);
    cycles_ = 1;
    execute(opcode);
    count(counts_cycles ? cycles_ : edges_);
    edges_ = 0;
    return cycles_;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("pic165x", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("ports", std::span(ports_));
      archive.sync("stack0", stack_[0]);
      archive.sync("stack1", stack_[1]);
      archive.sync("pc", pc_);
      archive.sync("w", w_);
      archive.sync("fsr", fsr_);
      archive.sync("status", status_);
      archive.sync("counter", counter_);
      archive.sync("counter_held", counter_held_);
      archive.sync("edges", edges_);
      archive.sync("rtcc", rtcc_);
    });
  }

  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::span<const std::uint8_t> rom() const { return rom_; }
  [[nodiscard]] std::uint16_t pc() const { return pc_; }
  [[nodiscard]] std::uint8_t w() const { return w_; }
  [[nodiscard]] std::uint8_t fsr() const { return static_cast<std::uint8_t>(fsr_ | kFsrOnes); }
  [[nodiscard]] std::uint8_t status() const { return static_cast<std::uint8_t>(status_ | kStatusOnes); }
  [[nodiscard]] std::uint8_t counter() const { return counter_; }
  [[nodiscard]] std::uint8_t latch(int port) const { return ports_[static_cast<std::size_t>(port)]; }
  void set_pc(std::uint16_t value) { pc_ = value & kPcMask; }
  void set_w(std::uint8_t value) { w_ = value; }
  void set_fsr(std::uint8_t value) { fsr_ = value & kFileMask; }
  void set_status(std::uint8_t value) { status_ = value & kFlags; }
  void set_counter(std::uint8_t value) { counter_ = value; }

private:
  static constexpr std::uint16_t kPcMask = 0x1FF;
  static constexpr std::uint8_t kFileMask = 0x1F;
  static constexpr std::uint8_t kFsrOnes = 0xE0; // bits that aren't there read as 1
  static constexpr std::uint8_t kStatusOnes = 0xF8;
  static constexpr std::uint8_t kCarry = 0x01;
  static constexpr std::uint8_t kDigitCarry = 0x02;
  static constexpr std::uint8_t kZero = 0x04;
  static constexpr std::uint8_t kFlags = 0x07;
  static constexpr std::uint16_t kToFile = 0x20; // the instruction's result goes to the register and not to W

  enum File : std::uint8_t { kIndirect, kCounterFile, kPcl, kStatus, kFsr, kPortA, kPortB, kPortC, kPortD };

  [[nodiscard]] bool has_port_a_latch() const { return model_ == Pic165xModel::Pic1650; }
  [[nodiscard]] int port_count() const { return model_ == Pic165xModel::Pic1650 ? 4 : 3; }
  [[nodiscard]] std::uint16_t word(std::uint16_t address) const {
    const std::size_t at = std::size_t{address} * 2;
    return static_cast<std::uint16_t>((rom_[at] | (rom_[at + 1] << 8)) & 0xFFF);
  }

  // ---- registers ----
  [[nodiscard]] std::uint8_t read_port(int port) {
    constexpr std::uint8_t kFourPins = 0x0F;
    if (model_ == Pic165xModel::Pic1655) {
      if (port == 0) {
        return link_.port_in(port) & kFourPins;
      }
      if (port == 1) {
        return latch(port); // nothing but an output
      }
    }
    // a pin that the chip holds low reads low, whatever is wired to it
    return link_.port_in(port) & latch(port);
  }
  [[nodiscard]] std::uint8_t read(std::uint8_t file) {
    if (file == kIndirect) {
      file = fsr_;
    }
    switch (file) {
    case kIndirect:
      return 0;
    case kCounterFile:
      return counter_;
    case kPcl:
      return static_cast<std::uint8_t>(pc_);
    case kStatus:
      return status();
    case kFsr:
      return fsr();
    default:
      break;
    }
    const int port = file - kPortA;
    return port < port_count() ? read_port(port) : ram_[file];
  }
  void write(std::uint8_t file, std::uint8_t value) {
    if (file == kIndirect) {
      file = fsr_;
    }
    switch (file) {
    case kIndirect:
      return;
    case kCounterFile:
      counter_ = value;
      counter_held_ = 2; // it doesn't count for two cycles
      return;
    case kPcl:
      pc_ = value; // bit 8 is cleared, as in a call
      ++cycles_;
      return;
    case kStatus:
      status_ = value & kFlags;
      return;
    case kFsr:
      fsr_ = value & kFileMask;
      return;
    default:
      break;
    }
    const int port = file - kPortA;
    if (port >= port_count()) {
      ram_[file] = value;
    } else if (port > 0 || has_port_a_latch()) {
      ports_[static_cast<std::size_t>(port)] = value;
      link_.port_out(port, value);
    }
  }

  void count(int edges) {
    if (counter_held_ > 0) {
      const int held = counter_held_;
      counter_held_ = held > cycles_ ? held - cycles_ : 0;
      edges -= held;
    }
    if (counter_held_ == 0 && edges > 0) {
      counter_ = static_cast<std::uint8_t>(counter_ + edges);
    }
  }

  // ---- arithmetic ----
  void set_flag(std::uint8_t flag, bool on) {
    status_ = static_cast<std::uint8_t>(on ? status_ | flag : status_ & ~flag);
  }
  // The flags change after the result is written, so that STATUS as the destination keeps them right.
  void store(std::uint16_t opcode, std::uint8_t value) {
    if ((opcode & kToFile) != 0) {
      write(opcode & kFileMask, value);
    } else {
      w_ = value;
    }
  }
  void store_and_test(std::uint16_t opcode, int result) {
    const auto value = static_cast<std::uint8_t>(result);
    store(opcode, value);
    set_flag(kZero, value == 0);
  }
  void skip_if(bool condition) {
    if (condition) {
      pc_ = static_cast<std::uint16_t>((pc_ + 1) & kPcMask);
      ++cycles_;
    }
  }
  void rotate(std::uint16_t opcode, std::uint8_t value, bool out) {
    store(opcode, value);
    set_flag(kCarry, out);
  }

  void execute(std::uint16_t opcode) {
    constexpr std::uint16_t kLiteral = 0xFF;
    const auto literal = static_cast<std::uint8_t>(opcode & kLiteral);
    const bool carry = (status_ & kCarry) != 0;
    switch (opcode >> 8) {
    case 0x0:
    case 0x1:
    case 0x2:
    case 0x3:
      on_byte(opcode, carry);
      break;
    case 0x4:
    case 0x5:
    case 0x6:
    case 0x7:
      on_bit(opcode);
      break;
    case 0x8: // RETLW
      w_ = literal;
      pc_ = stack_[1];
      stack_[1] = stack_[0];
      ++cycles_;
      break;
    case 0x9: // CALL, whose place has no bit 8
      stack_[0] = stack_[1];
      stack_[1] = pc_;
      pc_ = literal;
      ++cycles_;
      break;
    case 0xA:
    case 0xB: // GOTO
      pc_ = opcode & kPcMask;
      ++cycles_;
      break;
    case 0xC: // MOVLW
      w_ = literal;
      break;
    case 0xD: // IORLW
      w_ |= literal;
      set_flag(kZero, w_ == 0);
      break;
    case 0xE: // ANDLW
      w_ &= literal;
      set_flag(kZero, w_ == 0);
      break;
    default: // XORLW
      w_ ^= literal;
      set_flag(kZero, w_ == 0);
      break;
    }
  }

  void on_byte(std::uint16_t opcode, bool carry) {
    const auto file = static_cast<std::uint8_t>(opcode & kFileMask);
    const int operation = opcode >> 6;
    if (operation == 0) { // MOVWF, or NOP without the bit
      if ((opcode & kToFile) != 0) {
        write(file, w_);
      }
      return;
    }
    if (operation == 1) { // CLRF and CLRW
      store_and_test(opcode, 0);
      return;
    }
    const std::uint8_t value = read(file);
    const auto next = static_cast<std::uint8_t>(value + 1);
    const auto previous = static_cast<std::uint8_t>(value - 1);
    switch (operation) {
    case 0x2: { // SUBWF
      const bool borrow = value < w_;
      const bool digit_borrow = (value & 0x0F) < (w_ & 0x0F);
      store_and_test(opcode, value - w_);
      set_flag(kCarry, !borrow);
      set_flag(kDigitCarry, !digit_borrow);
      break;
    }
    case 0x3:
      store_and_test(opcode, previous);
      break;
    case 0x4:
      store_and_test(opcode, value | w_);
      break;
    case 0x5:
      store_and_test(opcode, value & w_);
      break;
    case 0x6:
      store_and_test(opcode, value ^ w_);
      break;
    case 0x7: { // ADDWF
      const int sum = value + w_;
      const int digits = (value & 0x0F) + (w_ & 0x0F);
      store_and_test(opcode, sum);
      set_flag(kCarry, sum > 0xFF);
      set_flag(kDigitCarry, digits > 0x0F);
      break;
    }
    case 0x8:
      store_and_test(opcode, value);
      break;
    case 0x9:
      store_and_test(opcode, ~value);
      break;
    case 0xA:
      store_and_test(opcode, next);
      break;
    case 0xB: // DECFSZ
      store(opcode, previous);
      skip_if(previous == 0);
      break;
    case 0xC: // RRF
      rotate(opcode, static_cast<std::uint8_t>((value >> 1) | (carry ? 0x80 : 0)), (value & 0x01) != 0);
      break;
    case 0xD: // RLF
      rotate(opcode, static_cast<std::uint8_t>((value << 1) | (carry ? 0x01 : 0)), (value & 0x80) != 0);
      break;
    case 0xE: // SWAPF
      store(opcode, static_cast<std::uint8_t>((value << 4) | (value >> 4)));
      break;
    default: // INCFSZ
      store(opcode, next);
      skip_if(next == 0);
      break;
    }
  }

  void on_bit(std::uint16_t opcode) {
    const auto file = static_cast<std::uint8_t>(opcode & kFileMask);
    const auto bit = static_cast<std::uint8_t>(1u << ((opcode >> 5) & 7));
    const std::uint8_t value = read(file);
    switch (opcode >> 8) {
    case 0x4:
      write(file, static_cast<std::uint8_t>(value & ~bit));
      break;
    case 0x5:
      write(file, static_cast<std::uint8_t>(value | bit));
      break;
    case 0x6:
      skip_if((value & bit) == 0);
      break;
    default:
      skip_if((value & bit) != 0);
      break;
    }
  }

  Link link_;
  Pic165xModel model_;
  std::span<const std::uint8_t> rom_;
  std::array<std::uint8_t, kRegisters> ram_{}; // the first few are the chip's own and stay 0 here
  std::array<std::uint8_t, 4> ports_{0xFF, 0xFF, 0xFF, 0xFF};
  std::array<std::uint16_t, 2> stack_{};
  std::uint16_t pc_ = kPcMask;
  std::uint8_t w_ = 0;
  std::uint8_t fsr_ = 0;
  std::uint8_t status_ = 0;
  std::uint8_t counter_ = 0;
  std::int32_t counter_held_ = 0;
  std::int32_t edges_ = 0;
  bool rtcc_ = false;
  int cycles_ = 0;
};

} // namespace vitrine::devices
