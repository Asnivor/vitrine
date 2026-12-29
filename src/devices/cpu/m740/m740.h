// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Olivier Galibert
// Derived from: MAME @ db241df3f0 src/devices/cpu/m6502/m740.cpp, om740.lst, dm740.lst
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// The Mitsubishi 740 family's processor: an NMOS 6502 with bit instructions, a zero-page immediate store, relative
// branches on any bit, and the T flag, which makes the accumulator instructions work on the zero-page byte at X.
//
// Each cycle is one call to Link, which lets one cycle of the machine's time pass and performs the access:
//
//   std::uint8_t read(std::uint16_t address);
//   void write(std::uint16_t address, std::uint8_t value);
//   void idle();   // a cycle whose access nothing can see (a dummy read)
//
// The stack is in page zero, as on the small parts of the family that have no RAM in page 1.
template <class Link>
class M740 {
public:
  static constexpr std::uint8_t kCarry = 0x01;
  static constexpr std::uint8_t kZero = 0x02;
  static constexpr std::uint8_t kIrqDisable = 0x04;
  static constexpr std::uint8_t kDecimal = 0x08;
  static constexpr std::uint8_t kBreak = 0x10;
  static constexpr std::uint8_t kIndexMode = 0x20; // T
  static constexpr std::uint8_t kOverflow = 0x40;
  static constexpr std::uint8_t kNegative = 0x80;

  explicit M740(Link& link) : link_(link) {}

  // The RESET pin's rise: the next execute() runs the reset sequence.
  void reset();
  // One instruction, one interrupt sequence, or one cycle of WIT's or STP's wait.
  void execute();

  // The interrupt with the highest priority of those pending and enabled: its vector's address. Zero is none.
  void set_interrupt(std::uint16_t vector) { interrupt_vector_ = vector; }
  // BRK's vector (the part's lowest-priority interrupt shares it).
  void set_brk_vector(std::uint16_t vector) { brk_vector_ = vector; }

  void sync_state(emu::StateArchive& archive);

  std::uint16_t pc = 0;
  std::uint8_t a = 0, x = 0, y = 0;
  std::uint8_t s = 0xFF;
  std::uint8_t p = kIrqDisable | kBreak;

private:
  // The eight operations on the accumulator, in the order of an opcode's top three bits (STA has its own path).
  enum class Operation : std::uint8_t { Or, And, Eor, Adc, Sta, Lda, Cmp, Sbc };

  std::uint8_t fetch() { return link_.read(pc++); }
  std::uint16_t fetch16();
  std::uint16_t read16_zero_page(std::uint8_t pointer);
  void push(std::uint8_t value) { link_.write(s--, value); }
  std::uint8_t pull() { return link_.read(++s); }

  std::uint16_t zero_page_indexed(std::uint8_t index);
  std::uint16_t absolute_indexed(std::uint8_t index);
  std::uint16_t indirect_x();
  std::uint16_t indirect_y();
  // The address of the accumulator group's operand (never the immediate form).
  std::uint16_t accumulator_address(std::uint8_t mode);

  void set_nz(std::uint8_t value);
  void set_flag(std::uint8_t flag, bool on) { p = static_cast<std::uint8_t>(on ? (p | flag) : (p & ~flag)); }
  void compare(std::uint8_t left, std::uint8_t right);
  std::uint8_t add(std::uint8_t left, std::uint8_t right);
  std::uint8_t subtract(std::uint8_t left, std::uint8_t right);
  std::uint8_t combine(Operation operation, std::uint8_t left, std::uint8_t right);
  std::uint8_t modify(std::uint8_t operation, std::uint8_t value);

  void branch(bool taken);
  void accumulator_instruction(std::uint8_t opcode);
  void modify_instruction(std::uint8_t opcode);
  void bit_instruction(std::uint8_t opcode);
  void other_instruction(std::uint8_t opcode);
  void interrupt(std::uint16_t vector, bool from_brk);

  Link& link_;
  std::uint16_t interrupt_vector_ = 0;
  std::uint16_t brk_vector_ = 0xFFF4;
  bool reset_pending_ = true;
  bool waiting_ = false;
  bool irq_inhibited_ = false; // the I flag as the last instruction found it, for CLI, SEI and PLP
};

} // namespace vitrine::devices

#include "devices/cpu/m740/m740.inl"
