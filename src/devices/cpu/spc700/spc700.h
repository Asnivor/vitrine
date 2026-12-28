// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/component/processor/spc700/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <string>

namespace vitrine::devices {

// Sony's SPC700, the processor in the Super Nintendo's sound unit.
//
// It stops between any two of its bus cycles: cycle() says what the next one is, and the machine calls complete() at
// the moment when it takes place, with the byte that is on the bus for a read. So the machine can hold it at a port
// until the other processor has got as far.
class Spc700 {
public:
  enum class Bus : std::uint8_t { Idle, Read, Write };
  struct Cycle {
    Bus bus = Bus::Read;
    std::uint16_t address = 0;
    std::uint8_t value = 0; // of a write
  };

  static constexpr std::uint8_t kCarry = 0x01;
  static constexpr std::uint8_t kZero = 0x02;
  static constexpr std::uint8_t kInterrupt = 0x04;
  static constexpr std::uint8_t kHalfCarry = 0x08;
  static constexpr std::uint8_t kBreak = 0x10;
  static constexpr std::uint8_t kDirectPage = 0x20; // the direct page is 0100-01FF
  static constexpr std::uint8_t kOverflow = 0x40;
  static constexpr std::uint8_t kNegative = 0x80;

  // Begins at the address that its vector at FFFE holds.
  void reset(std::uint16_t entry);

  [[nodiscard]] const Cycle& cycle() const { return cycle_; }
  void complete(std::uint8_t value = 0);
  // The next cycle fetches an instruction's first byte.
  [[nodiscard]] bool at_instruction() const { return fetching_; }

  void sync_state(emu::StateArchive& archive);

  // ---- the registers ----
  std::uint8_t a = 0;
  std::uint8_t x = 0;
  std::uint8_t y = 0;
  std::uint8_t s = 0xEF;
  std::uint8_t psw = kZero;
  std::uint16_t pc = 0;

private:
  void fetch();
  void run_to_next_cycle();
  void idle() { cycle_ = {Bus::Idle, pc, 0}; }
  void read(std::uint16_t address) { cycle_ = {Bus::Read, address, 0}; }
  void write(std::uint16_t address, std::uint8_t value) { cycle_ = {Bus::Write, address, value}; }
  void push(std::uint8_t value);

  [[nodiscard]] std::uint16_t direct(unsigned offset) const {
    return static_cast<std::uint16_t>((psw & kDirectPage) << 3 | (offset & 0xFF));
  }
  [[nodiscard]] bool flag(std::uint8_t which) const { return (psw & which) != 0; }
  void set_flag(std::uint8_t which, bool on) { psw = static_cast<std::uint8_t>(on ? psw | which : psw & ~which); }
  std::uint8_t set_nz(unsigned value);
  std::uint8_t add(unsigned left, unsigned right);
  void compare(unsigned left, unsigned right);
  std::uint8_t combine(unsigned left, unsigned right); // what the opcode's column of eight does
  std::uint8_t shift(std::uint8_t value);
  [[nodiscard]] bool branch_taken();
  void word_operation();
  void multiply();
  void divide();
  void adjust_after_add();
  void adjust_after_subtract();
  void carry_from_bit();
  void put_bit();
  void set_a_flag();
  void transfer();

  Cycle cycle_;
  bool fetching_ = true;
  std::uint8_t opcode_ = 0;
  std::uint8_t step_ = 0; // in the opcode's list
  std::uint16_t address_ = 0;
  std::uint16_t word_ = 0;
  std::uint8_t data_ = 0;
  std::uint8_t other_ = 0; // a second operand, a branch's distance, or a bit's number
};

struct Spc700Line {
  std::string text;
  int length = 1;
};
// One instruction from its bytes (three are enough).
[[nodiscard]] Spc700Line disassemble_spc700(std::uint16_t address, const std::uint8_t (&bytes)[3]);

} // namespace vitrine::devices
