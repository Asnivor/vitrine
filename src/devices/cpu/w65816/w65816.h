// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// What a read cycle is for, as the VDA, VPA and VPB pins show it.
enum class W65816Read : std::uint8_t {
  Opcode,  // VDA and VPA: an instruction's first byte
  Program, // VPA: an operand
  Data,    // VDA: data, pointers and the stack
  Vector   // VDA and VPB: an interrupt vector (a machine may map its vectors elsewhere)
};

// The Western Design Center W65C816S: a 6502 with 16-bit registers and a 24-bit address space (the Apple IIGS, the
// Super Nintendo's 5A22). Written from the W65C816S data sheet (its table 5-7, the instruction operation: every cycle's
// address) and checked against the SingleStepTests 65816 set, which has every cycle's address, data and status pins.
//
// The processor drives the machine: execute() runs one instruction, and each of its cycles is one call to Link, which
// lets the machine's time pass (stretching the cycle as its own bus needs) and performs the access. Link provides
//
//   std::uint8_t read(std::uint32_t address, W65816Read kind);
//   void write(std::uint32_t address, std::uint8_t value);
//   void internal(std::uint32_t address);   // VDA and VPA low: no access, the address is what the bus shows
//
// with 24-bit addresses, called directly (no virtual dispatch). The interrupt lines may change inside any of them. The
// lines are sampled as each cycle starts, so an interrupt is taken after the instruction whose last cycle began with it
// pending, and an instruction that changes I in its last cycle (CLI, SEI, PLP, REP, SEP) lets one more run.
//
// RDY has no pin here: a machine that holds the processor does it inside Link, by letting its time pass.
template <class Link>
class W65816 {
public:
  // ---- the status register ----
  static constexpr std::uint8_t kCarry = 0x01;
  static constexpr std::uint8_t kZero = 0x02;
  static constexpr std::uint8_t kIrqDisable = 0x04;
  static constexpr std::uint8_t kDecimal = 0x08;
  static constexpr std::uint8_t kIndex8 = 0x10;  // X: 8-bit index registers (native mode); B as pushed in emulation
  static constexpr std::uint8_t kMemory8 = 0x20; // M: 8-bit accumulator and memory (native mode); always 1 in emulation
  static constexpr std::uint8_t kOverflow = 0x40;
  static constexpr std::uint8_t kNegative = 0x80;

  explicit W65816(Link& link) : link_(link) { power_on(); }

  // Power-on: fixed register contents, and the reset sequence to come.
  void power_on();
  // The RES line: the reset sequence runs at the next execute(). It also ends WAI and STP.
  void reset() { reset_pending_ = true; }

  // One instruction, one interrupt sequence, one iteration of a block move, or one cycle of WAI's or STP's wait.
  void execute();

  // ---- the lines ----
  void set_irq(bool asserted) { irq_line_ = asserted; } // level-sensitive
  void set_nmi(bool asserted) {                         // edge-sensitive
    if (asserted && !nmi_line_) {
      nmi_latch_ = true;
    }
    nmi_line_ = asserted;
  }
  // ABORT, pulsed during an instruction's cycles: the instruction runs to its end but no register changes, and the
  // abort sequence follows with the aborted instruction's address on the stack.
  void abort() { abort_latch_ = true; }

  // ---- the pins, for Link ----
  [[nodiscard]] bool memory_lock() const { return memory_lock_; } // MLB: a read-modify-write's data cycles

  // ---- what it is doing ----
  [[nodiscard]] bool waiting() const { return waiting_; }
  [[nodiscard]] bool stopped() const { return stopped_; }
  // True if the next execute() starts an interrupt or reset sequence rather than the instruction at PC.
  [[nodiscard]] bool interrupt_due() const { return reset_pending_ || interrupt_pending_ || abort_due_; }
  // The address of the instruction being run (PC moves on as its operands are read).
  [[nodiscard]] std::uint32_t instruction_address() const { return instruction_address_; }

  // The registers as a debugger, a snapshot or a test sets them. set_p() and set_e() keep the widths consistent.
  void set_p(std::uint8_t value);
  void set_e(bool emulation);
  // Forgets pending lines and waits, so the next execute() runs the instruction at PC.
  void start_clean();

  void sync_state(emu::StateArchive& archive);

  // ---- the registers ----
  std::uint16_t a = 0; // C: B in the high byte, A in the low
  std::uint16_t x = 0, y = 0;
  std::uint16_t s = 0x01FF;
  std::uint16_t d = 0;
  std::uint16_t pc = 0;
  std::uint8_t pbr = 0, dbr = 0;
  std::uint8_t p = 0x34;
  bool e = true;
  std::uint64_t cycles = 0;

private:
  // How an effective address was formed, for the cycle a page cross or a write adds.
  enum class Access : std::uint8_t { Read, Write };
  enum class Interrupt : std::uint8_t { Irq, Nmi, Abort, Brk, Cop, Reset };

  // An operand's address, and where its second byte is: the next address in the 24-bit space, or in bank 0 (the
  // direct page and the stack).
  struct Operand {
    std::uint32_t address;
    bool bank_zero;
    [[nodiscard]] std::uint32_t high() const {
      return bank_zero ? ((address + 1) & 0xFFFF) : ((address + 1) & 0xFFFFFF);
    }
  };

  // ---- the cycles ----
  void begin_cycle();
  std::uint8_t read(std::uint32_t address, W65816Read kind = W65816Read::Data);
  void write(std::uint32_t address, std::uint8_t value);
  void internal_at(std::uint32_t address);
  void internal() { internal_at(bus_address_); } // the bus keeps its last address
  void internal_pc() { internal_at(program_address()); }

  [[nodiscard]] std::uint32_t program_address() const { return (static_cast<std::uint32_t>(pbr) << 16) | pc; }
  std::uint8_t fetch();
  std::uint16_t fetch16();

  // ---- the stack: push8/pull8 wrap in page 1 in emulation mode, the long forms (the 65816's own instructions) use
  // all of S and restore its high byte at the end ----
  void push8(std::uint8_t value);
  std::uint8_t pull8();
  void push8_long(std::uint8_t value);
  std::uint8_t pull8_long();
  void end_long_stack();
  void push_register(std::uint16_t value, bool wide);
  std::uint16_t pull_register(bool wide);

  // ---- addressing ----
  [[nodiscard]] std::uint32_t direct(std::uint16_t offset) const;
  std::uint16_t fetch_direct();
  std::uint16_t read_direct_pointer(std::uint16_t offset);
  std::uint32_t read_direct_long_pointer();
  void index_penalty(std::uint32_t base, std::uint16_t index, Access access);
  Operand direct_operand();
  Operand direct_indexed(std::uint16_t index);
  Operand direct_indexed_indirect();
  Operand direct_indirect();
  Operand direct_indirect_indexed(Access access);
  Operand direct_long();
  Operand direct_long_indexed();
  Operand absolute();
  Operand absolute_indexed(std::uint16_t index, Access access);
  Operand absolute_long(std::uint16_t index);
  Operand stack_relative();
  Operand stack_relative_indirect_indexed();
  // The eight addressing modes the accumulator instructions share, from the opcode's low five bits.
  Operand accumulator_operand(std::uint8_t opcode, Access access);

  // ---- data ----
  [[nodiscard]] bool memory8() const { return (p & kMemory8) != 0; }
  [[nodiscard]] bool index8() const { return (p & kIndex8) != 0; }
  std::uint16_t load(const Operand& operand, bool narrow);
  void store(const Operand& operand, std::uint16_t value, bool narrow);
  std::uint16_t immediate(bool narrow);
  void set_nz(std::uint16_t value, bool narrow);
  void set_flag(std::uint8_t flag, bool on);
  void set_a(std::uint16_t value); // by M's width, with N and Z
  void set_x(std::uint16_t value);
  void set_y(std::uint16_t value);
  [[nodiscard]] std::uint16_t s_low_forced(std::uint16_t value) const;

  // ---- operations ----
  void add(std::uint16_t value);      // ADC
  void subtract(std::uint16_t value); // SBC
  void add_decimal(std::uint16_t value, bool subtracting);
  void compare(std::uint16_t reg, std::uint16_t value, bool narrow);
  void bit_test(std::uint16_t value);
  void accumulator_operation(std::uint8_t opcode, std::uint16_t value);
  std::uint16_t modify(std::uint8_t opcode, std::uint16_t value);
  void read_modify_write(std::uint8_t opcode, const Operand& operand);
  void branch(bool taken);
  void block_move(int step);
  void interrupt(Interrupt kind);
  void run_opcode(std::uint8_t opcode);

  Link& link_;
  std::uint32_t bus_address_ = 0;
  std::uint32_t instruction_address_ = 0;
  bool irq_line_ = false;
  bool nmi_line_ = false;
  bool nmi_latch_ = false;
  bool abort_latch_ = false;       // ABORT fell during this instruction
  bool abort_due_ = false;         // the abort sequence comes next
  bool reset_pending_ = true;
  bool interrupt_pending_ = false; // as sampled at the start of the latest cycle
  bool waiting_ = false;
  bool stopped_ = false;
  bool memory_lock_ = false;
};

} // namespace vitrine::devices

#include "devices/cpu/w65816/w65816.inl"
