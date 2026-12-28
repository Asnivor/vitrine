// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/devices/cpu/ucom4/ (ucom4.cpp, ucom4op.cpp)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew as one C++ class template over
// the machine's pins (no virtual calls), a whole instruction at a time, with the timer counted in machine cycles;
// savestates go in Vitrine's archive.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

namespace vitrine::devices {

// Of the uCOM-43: the uPD553 (and the 546 and 650, which differ from it only electrically) and the uPD557L in a smaller
// case, with fewer ports. Of the uCOM-44, with half the memory, no timer and fewer instructions: the uPD552.
enum class Ucom4Model { D553, D557, D552 };

// NEC's four-bit processors of the uCOM-4 family.
//
// An instruction takes one to three machine cycles of four periods of the oscillator. Ports A and B are inputs, C and D
// go both ways, and E to I are outputs. A port reads as high where the program or the machine makes it so.
//
// Link is the machine around the chip, called directly (no virtual dispatch):
//
//   void instruction_start(std::uint16_t address);     // before each opcode's fetch
//   std::uint8_t read_port(int port);                  // what the machine puts on a port, 0 (A) to 3 (D)
//   void write_port(int port, std::uint8_t lines);     // 2 (C) to 8 (I)
//   void tick();                                       // a machine cycle goes by
template <class Link>
class Ucom4 {
public:
  static constexpr int kPeriods = 4; // of the oscillator, to a machine cycle
  enum Port : int { kA, kB, kC, kD, kE, kF, kG, kH, kI };

  Ucom4(Link& link, Ucom4Model model, std::vector<std::uint8_t> rom)
      : link_(link), model_(model), rom_(std::move(rom)) {
    if (rom_.size() != rom_size(model)) {
      throw std::runtime_error("The program for this chip has the wrong size.");
    }
  }

  [[nodiscard]] static constexpr std::size_t rom_size(Ucom4Model model) {
    return model == Ucom4Model::D552 ? 0x400 : 0x800;
  }

  // The battery goes in.
  void power_on() {
    ram_.fill(0);
    stack_ = {};
    a_ = low_ = high_ = 0;
    carry_ = saved_carry_ = false;
    timed_ = false;
    reset();
  }
  void reset() {
    pc_ = 0;
    previous_ = opcode_ = 0;
    skip_ = false;
    timer_ = 0;
    pin_ = asked_ = false;
    enabled_ = !extended();
    for (int port = kC; port <= kI; ++port) {
      put(port, 0);
    }
  }

  // Carries out an instruction, or skips it, after an interrupt that waits.
  void step() {
    if (asked_ && enabled_ && (opcode_ & 0xF0) != 0x90 && opcode_ != 0x31 && !skip_) {
      cycle();
      push();
      pc_ = 0x3C;
      asked_ = false;
      enabled_ = !extended();
    }
    previous_ = opcode_;
    fetched_at_ = pc_;
    link_.instruction_start(pc_);
    opcode_ = fetch();
    std::uint8_t operand = 0;
    if (has_operand(opcode_)) {
      operand = fetch();
    }
    if (skip_) {
      skip_ = false;
      opcode_ = 0;
    }
    execute(opcode_, operand);
  }

  // The pin INT: its rising edge asks for an interrupt.
  void set_interrupt(bool high) {
    asked_ = asked_ || (high && !pin_);
    pin_ = high;
  }

  [[nodiscard]] static constexpr bool has_operand(std::uint8_t opcode) {
    return (opcode & 0xFC) == 0x14 || (opcode & 0xF0) == 0xA0 || opcode == 0x1E;
  }

  // ---- for the debugger ----
  [[nodiscard]] std::uint8_t peek_rom(std::uint16_t address) const { return rom_[address & (rom_.size() - 1)]; }
  [[nodiscard]] std::span<const std::uint8_t> rom() const { return rom_; }
  [[nodiscard]] std::uint16_t next_address() const { return pc_; }
  void set_next_address(std::uint16_t address) { pc_ = static_cast<std::uint16_t>(address & (rom_.size() - 1)); }
  [[nodiscard]] std::uint16_t fetched_at() const { return fetched_at_; }
  [[nodiscard]] std::uint8_t accumulator() const { return a_; }
  void set_accumulator(std::uint8_t value) { a_ = value & 0xF; }
  [[nodiscard]] std::uint8_t data_pointer() const { return static_cast<std::uint8_t>(high_ << 4 | low_); }
  void set_data_pointer(std::uint8_t value) {
    high_ = value >> 4;
    low_ = value & 0xF;
  }
  [[nodiscard]] bool carry() const { return carry_; }
  void set_carry(bool carry) { carry_ = carry; }
  // A nibble to a byte. The uCOM-43's registers X, Y, R, S, W, Z and F are its last seven, from the end.
  [[nodiscard]] std::span<std::uint8_t> ram() { return std::span(ram_).first(ram_mask() + std::size_t{1}); }

  void sync_state(emu::StateArchive& archive) {
    archive.section("ucom4", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("stack", std::span(stack_));
      archive.sync("pc", pc_);
      archive.sync("fetched_at", fetched_at_);
      archive.sync("opcode", opcode_);
      archive.sync("previous", previous_);
      archive.sync("skip", skip_);
      archive.sync("a", a_);
      archive.sync("dpl", low_);
      archive.sync("dph", high_);
      archive.sync("carry", carry_);
      archive.sync("saved_carry", saved_carry_);
      archive.sync("timer", timer_);
      archive.sync("timed", timed_);
      archive.sync("pin", pin_);
      archive.sync("asked", asked_);
      archive.sync("enabled", enabled_);
      archive.sync_array("ports", std::span(ports_));
    });
  }

private:
  static constexpr std::size_t kPorts = 16; // as many as DPL can name
  // The uCOM-43's registers in memory, counted back from its end.
  enum Register : unsigned { kX, kY, kR, kS, kW, kZ, kFlags };

  [[nodiscard]] bool extended() const { return model_ != Ucom4Model::D552; }
  [[nodiscard]] unsigned ram_mask() const { return extended() ? 0x7F : 0x3F; }

  void cycle() {
    if (timer_ != 0 && --timer_ == 0) {
      timed_ = true;
    }
    link_.tick();
  }
  // The upper three bits of the program counter don't count.
  [[nodiscard]] std::uint8_t fetch() {
    const std::uint8_t value = peek_rom(pc_);
    pc_ = static_cast<std::uint16_t>((pc_ & 0x700) | ((pc_ + 1) & 0xFF));
    cycle();
    return value;
  }

  void push() {
    stack_[2] = stack_[1];
    stack_[1] = stack_[0];
    stack_[0] = pc_;
  }
  void pop() {
    pc_ = stack_[0];
    if (extended()) { // the uCOM-44 has the one
      stack_[0] = stack_[1];
      stack_[1] = stack_[2];
    }
  }

  // ---- the memory ----
  [[nodiscard]] std::uint8_t& cell() { return ram_[(static_cast<unsigned>(high_) << 4 | low_) & ram_mask()]; }
  [[nodiscard]] std::uint8_t& in_memory(Register which) { return ram_[ram_mask() - which]; }

  // ---- the ports ----
  [[nodiscard]] std::uint8_t take(int port) {
    if (port > kD || (model_ == Ucom4Model::D557 && port == kB)) {
      return 0;
    }
    const unsigned held_here = port >= kC ? held(port) : 0u;
    return static_cast<std::uint8_t>((link_.read_port(port) | held_here) & 0xF);
  }
  void put(int port, unsigned value) {
    unsigned lines = value & 0xF;
    if (model_ == Ucom4Model::D557) {
      if (port == kH || port == kI) {
        return;
      }
      lines &= port == kG ? 1u : 0xFu;
    }
    ports_[static_cast<std::size_t>(port)] = static_cast<std::uint8_t>(lines);
    if (port >= kC && port <= kI) {
      link_.write_port(port, static_cast<std::uint8_t>(port == kI ? lines & 7 : lines));
    }
  }
  [[nodiscard]] unsigned held(int port) const { return ports_[static_cast<std::size_t>(port)]; }

  // ---- the instructions ----
  void next_low() {
    low_ = (low_ + 1) & 0xF;
    skip_ = low_ == 0;
  }
  void previous_low() {
    low_ = (low_ - 1) & 0xF;
    skip_ = low_ == 0xF;
  }
  void exchange(unsigned file) {
    std::swap(a_, cell());
    high_ = static_cast<std::uint8_t>(high_ ^ file);
  }
  void add_with_carry() {
    const unsigned sum = static_cast<unsigned>(a_) + cell() + (carry_ ? 1u : 0u);
    a_ = sum & 0xF;
    carry_ = sum > 0xF;
  }

  void execute(std::uint8_t opcode, std::uint8_t operand) {
    switch (opcode >> 4) {
    case 0x8: // LDZ
      high_ = 0;
      low_ = opcode & 0xF;
      return;
    case 0x9: // LI: a row of them loads only the first
      if ((previous_ & 0xF0) != 0x90) {
        a_ = opcode & 0xF;
      }
      return;
    case 0xA: // JMP, CAL
      if ((opcode & 8) != 0) {
        push();
      }
      pc_ = static_cast<std::uint16_t>(((opcode & 7u) << 8 | operand) & (rom_.size() - 1));
      return;
    case 0xB: // CZP
      push();
      pc_ = static_cast<std::uint16_t>((opcode & 0xF) << 2);
      return;
    case 0xC:
    case 0xD:
    case 0xE:
    case 0xF: // JCP
      pc_ = static_cast<std::uint16_t>((pc_ & ~0x3Fu) | (opcode & 0x3Fu));
      return;
    default:
      break;
    }
    if (!execute_with_bit(opcode) && !execute_single(opcode, operand) && extended()) {
      execute_extended(opcode, operand);
    }
  }

  // Those with a bit's number, or a file's, in the last two bits.
  bool execute_with_bit(std::uint8_t opcode) {
    const unsigned which = opcode & 3u;
    const unsigned bit = 1u << which;
    switch (opcode & 0xFC) {
    case 0x24: // TAB
      skip_ = (a_ & bit) != 0;
      return true;
    case 0x28: // XM
      exchange(which);
      return true;
    case 0x2C: // XMD
      exchange(which);
      previous_low();
      return true;
    case 0x34: // CMB
      skip_ = ((unsigned{a_} ^ cell()) & bit) == 0;
      return true;
    case 0x38: // LM
      a_ = cell();
      high_ = static_cast<std::uint8_t>(high_ ^ which);
      return true;
    case 0x3C: // XMI
      exchange(which);
      next_low();
      return true;
    case 0x50: // TPB
      skip_ = (take(low_) & bit) != 0;
      return true;
    case 0x54: // TPA
      skip_ = (take(kA) & bit) != 0;
      return true;
    case 0x58: // TMB
      skip_ = (cell() & bit) != 0;
      return true;
    case 0x60: // RPB
      put(low_, held(low_) & ~bit);
      return true;
    case 0x64: // REB
      cycle();
      put(kE, held(kE) & ~bit);
      return true;
    case 0x68: // RMB
      cell() = static_cast<std::uint8_t>(cell() & ~bit);
      return true;
    case 0x70: // SPB
      put(low_, held(low_) | bit);
      return true;
    case 0x74: // SEB
      cycle();
      put(kE, held(kE) | bit);
      return true;
    case 0x78: // SMB
      cell() = static_cast<std::uint8_t>(cell() | bit);
      return true;
    default:
      return false;
    }
  }

  bool execute_single(std::uint8_t opcode, std::uint8_t operand) {
    switch (opcode) {
    case 0x00: // NOP
      return true;
    case 0x02: // S
      cell() = a_;
      return true;
    case 0x03: // TIT
      skip_ = asked_;
      asked_ = false;
      return true;
    case 0x04: // TC
      skip_ = carry_;
      return true;
    case 0x06: // DAA
      a_ = (a_ + 6) & 0xF;
      return true;
    case 0x07: // TAL
      low_ = a_;
      return true;
    case 0x08: { // AD
      const unsigned sum = static_cast<unsigned>(a_) + cell();
      a_ = sum & 0xF;
      skip_ = sum > 0xF;
      return true;
    }
    case 0x09: // ADS
      add_with_carry();
      skip_ = carry_;
      return true;
    case 0x0A: // DAS
      a_ = (a_ + 10) & 0xF;
      return true;
    case 0x0B: // CLC
      carry_ = false;
      return true;
    case 0x0C: // CM
      skip_ = a_ == cell();
      return true;
    case 0x0D: // INC
      a_ = (a_ + 1) & 0xF;
      skip_ = a_ == 0;
      return true;
    case 0x0E: // OP
      put(low_, a_);
      return true;
    case 0x0F: // DEC
      a_ = (a_ - 1) & 0xF;
      skip_ = a_ == 0xF;
      return true;
    case 0x10: // CMA
      a_ ^= 0xF;
      return true;
    case 0x11: // CIA
      a_ = static_cast<std::uint8_t>(-a_ & 0xF);
      return true;
    case 0x12: // TLA
      a_ = low_;
      return true;
    case 0x13: // DED
      previous_low();
      return true;
    case 0x15: // LDI
      high_ = operand >> 4;
      low_ = operand & 0xF;
      return true;
    case 0x16: // CLI
      skip_ = low_ == (operand & 0xF);
      return true;
    case 0x17: // CI
      skip_ = a_ == (operand & 0xF);
      return true;
    case 0x18: // EXL
      a_ ^= cell();
      return true;
    case 0x19: // ADC
      add_with_carry();
      return true;
    case 0x1B: // STC
      carry_ = true;
      return true;
    case 0x1E: // OCD
      put(kD, operand >> 4u);
      put(kC, operand & 0xFu);
      return true;
    case 0x32: // IP
      a_ = take(low_);
      return true;
    case 0x33: // IND
      next_low();
      return true;
    case 0x40: // IA
      cycle();
      a_ = take(kA);
      return true;
    case 0x41: // JPA
      cycle();
      pc_ = static_cast<std::uint16_t>((pc_ & ~0x3Fu) | unsigned{a_} << 2);
      return true;
    case 0x44: // OE
      cycle();
      put(kE, a_);
      return true;
    case 0x48: // RT
      cycle();
      pop();
      return true;
    case 0x49: // RTS
      cycle();
      pop();
      skip_ = true;
      return true;
    default:
      return false;
    }
  }

  // The uCOM-43's own.
  void execute_extended(std::uint8_t opcode, std::uint8_t operand) {
    const unsigned bit = 1u << (opcode & 3u);
    switch (opcode & 0xFC) {
    case 0x20: // FBF
      cycle();
      skip_ = (in_memory(kFlags) & bit) == 0;
      return;
    case 0x5C: // FBT
      cycle();
      skip_ = (in_memory(kFlags) & bit) != 0;
      return;
    case 0x6C: // RFB
      cycle();
      in_memory(kFlags) = static_cast<std::uint8_t>(in_memory(kFlags) & ~bit);
      return;
    case 0x7C: // SFB
      cycle();
      in_memory(kFlags) = static_cast<std::uint8_t>(in_memory(kFlags) | bit);
      return;
    default:
      break;
    }
    switch (opcode) {
    case 0x01: // DI
      enabled_ = false;
      return;
    case 0x05: // TTM
      skip_ = timed_;
      return;
    case 0x14: { // STM
      constexpr int kStep = 63;
      timed_ = false;
      timer_ = static_cast<std::uint16_t>(((operand & 0x3F) + 1) * kStep);
      return;
    }
    case 0x1A: // XC
      std::swap(carry_, saved_carry_);
      return;
    case 0x1D: // INM
      cell() = (cell() + 1) & 0xF;
      skip_ = cell() == 0;
      return;
    case 0x1F: // DEM
      cell() = (cell() - 1) & 0xF;
      skip_ = cell() == 0xF;
      return;
    case 0x30: { // RAR
      const bool out = (a_ & 1) != 0;
      a_ = static_cast<std::uint8_t>(a_ >> 1 | (carry_ ? 8 : 0));
      carry_ = out;
      return;
    }
    case 0x31: // EI
      enabled_ = true;
      return;
    case 0x42: // TAZ
      cycle();
      in_memory(kZ) = a_;
      return;
    case 0x43: // TAW
      cycle();
      in_memory(kW) = a_;
      return;
    case 0x46: // TLY
      cycle();
      in_memory(kY) = low_;
      return;
    case 0x47: // THX
      cycle();
      in_memory(kX) = high_;
      return;
    case 0x4A: // XAZ
      cycle();
      std::swap(a_, in_memory(kZ));
      return;
    case 0x4B: // XAW
      cycle();
      std::swap(a_, in_memory(kW));
      return;
    case 0x4C: // XLS
      cycle();
      std::swap(low_, in_memory(kS));
      return;
    case 0x4D: // XHR
      cycle();
      std::swap(high_, in_memory(kR));
      return;
    case 0x4E: // XLY
      cycle();
      std::swap(low_, in_memory(kY));
      return;
    case 0x4F: // XHX
      cycle();
      std::swap(high_, in_memory(kX));
      return;
    default: // nothing known
      return;
    }
  }

  Link& link_;
  Ucom4Model model_;
  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, 0x80> ram_{};
  std::array<std::uint16_t, 3> stack_{};
  std::uint16_t pc_ = 0;
  std::uint16_t fetched_at_ = 0;
  std::uint8_t opcode_ = 0;
  std::uint8_t previous_ = 0;
  bool skip_ = false;
  std::uint8_t a_ = 0;
  std::uint8_t low_ = 0;  // DPL
  std::uint8_t high_ = 0; // DPH
  bool carry_ = false;
  bool saved_carry_ = false;
  std::uint16_t timer_ = 0; // cycles until it is done; 0: it doesn't run
  bool timed_ = false;
  bool pin_ = false;
  bool asked_ = false;
  bool enabled_ = false;
  std::array<std::uint8_t, kPorts> ports_{};
};

} // namespace vitrine::devices
