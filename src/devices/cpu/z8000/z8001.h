// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/devices/cpu/z8000/z8000.cpp and z8000ops.hxx (BSD-3-Clause, copyright-holders Juergen
//               Buchmueller, Ernesto Corvi)

#pragma once

#include "devices/cpu/z8000/z8000_registers.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// What the chip's status lines say an access is for. A machine may give each a memory of its own.
enum class Z8000Space : std::uint8_t { Program, Data, Stack };

// The interrupts that a device is asked to identify itself for.
enum class Z8000Acknowledge : std::uint8_t { SegmentTrap, NonMaskable, NonVectored, Vectored };

// The Zilog Z8001, the 16-bit processor of 1979 with 128 segments of 64K. An address is 23 bits here, the segment in
// bits 22 to 16; an offset wraps within its segment.
//
// What it asks of the machine, through Link. Word addresses are even:
//
//   std::uint16_t read_word(Z8000Space space, std::uint32_t address);
//   std::uint8_t read_byte(Z8000Space space, std::uint32_t address);
//   void write_word(Z8000Space space, std::uint32_t address, std::uint16_t value);
//   void write_byte(Z8000Space space, std::uint32_t address, std::uint8_t value);
//   std::uint16_t input_word(std::uint16_t port, bool special);               // the port is even
//   std::uint8_t input_byte(std::uint16_t port, bool special);
//   void output_word(std::uint16_t port, bool special, std::uint16_t value);
//   void output_byte(std::uint16_t port, bool special, std::uint8_t value);
//   std::uint16_t acknowledge(Z8000Acknowledge which);                        // the word the device puts on the bus
//   void instruction(std::uint32_t address);                                  // before each, for debugging
//
// Time is counted an instruction at a time, from the tables of Zilog's Z8000 CPU Reference Manual (1982), which give
// each addressing mode's clocks for non-segmented code and for short and long segmented addresses. The clocks are added
// before the instruction's memory and port accesses. Behaviour that the manual leaves open follows measurements of a
// real chip (github.com/tpaxia/z8000_test), which are also this processor's tests.
//
// There is no extended processing unit: its instructions trap, unless the FCW says that there is one.
template <class Link>
class Z8001 : public Z8000Registers {
public:
  explicit Z8001(Link& link) : link_(link) {}

  void power_on() {
    clear_registers();
    program_status_segment_ = 0;
    program_status_offset_ = 0;
    refresh_ = 0;
    nmi_line_ = false;
    segment_trap_line_ = false;
    vectored_line_ = false;
    non_vectored_line_ = false;
    multi_micro_in_ = false;
    reset();
  }
  // The RESET line: the FCW and the program counter come from the program memory's addresses 2 and 4.
  void reset();

  // One instruction, one turn of a repeating one, one interrupt or, in HALT, three clocks.
  void step();

  // ---- lines; `on` is the asserted level ----
  void set_nmi(bool on) {
    nmi_pending_ = nmi_pending_ || (on && !nmi_line_);
    nmi_line_ = on;
  }
  void set_segment_trap(bool on) { segment_trap_line_ = on; }
  void set_vectored(bool on) { vectored_line_ = on; }
  void set_non_vectored(bool on) { non_vectored_line_ = on; }
  void set_multi_micro_in(bool on) { multi_micro_in_ = on; }
  [[nodiscard]] bool multi_micro_out() const { return multi_micro_out_; }

  [[nodiscard]] bool halted() const { return halted_; }
  [[nodiscard]] std::uint32_t program_counter() const { return address_in(program_segment_, program_offset_); }
  void set_program_counter(std::uint32_t address) {
    program_segment_ = static_cast<std::uint16_t>((address >> 8) & 0x7F00);
    program_offset_ = static_cast<std::uint16_t>(address & 0xFFFE);
    halted_ = false;
    repeating_ = false;
  }
  // The segment word as it was loaded: bit 15 comes back out with return addresses.
  void set_program_segment(std::uint16_t word) { program_segment_ = word & 0xFF00; }
  [[nodiscard]] std::uint32_t stack_pointer() const { return register_address(stack_register()); }
  [[nodiscard]] std::uint16_t program_status_segment() const { return program_status_segment_; }
  [[nodiscard]] std::uint16_t program_status_offset() const { return program_status_offset_; }

  // Clocks since power on. A machine may add wait states or time that the bus was taken for.
  [[nodiscard]] std::int64_t cycles() const { return cycles_; }
  void add_cycles(int count) { cycles_ += count; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr unsigned kNormalStack = 15;
  static constexpr unsigned kSegmentedStack = 14;
  static constexpr int kTrapCycles = 39;    // a system call's, and taken for the other traps too
  static constexpr int kReservedCycles = 10; // for codes that mean nothing: an estimate

  struct Operand {
    Z8000Space space = Z8000Space::Data;
    std::uint32_t address = 0;
  };
  // The three memory addressing modes and registers, in an opcode's top two bits.
  enum Mode : unsigned { kIndirect = 0, kDirect = 1, kRegister = 2 };

  // ---- addresses ----
  [[nodiscard]] static std::uint32_t address_in(std::uint16_t segment_word, std::uint16_t offset) {
    return static_cast<std::uint32_t>(segment_word & 0x7F00) << 8 | offset;
  }
  [[nodiscard]] static std::uint32_t offset_by(std::uint32_t address, unsigned amount) {
    return (address & 0x7F'0000) | ((address + amount) & 0xFFFF);
  }
  [[nodiscard]] unsigned stack_register() const { return segmented() ? kSegmentedStack : kNormalStack; }
  // The address in a register, or in segmented mode in a pair.
  [[nodiscard]] std::uint32_t register_address(unsigned index) const {
    if (segmented()) {
      return address_in(word_register(index & 14), word_register(index | 1));
    }
    return address_in(program_segment_, word_register(index));
  }
  void step_register(unsigned index, int amount) {
    const unsigned offset = segmented() ? index | 1 : index;
    set_word_register(offset, static_cast<std::uint16_t>(word_register(offset) + amount));
  }
  [[nodiscard]] Z8000Space register_space(unsigned index) const {
    return index == stack_register() ? Z8000Space::Stack : Z8000Space::Data;
  }
  [[nodiscard]] Operand register_operand(unsigned index) const {
    return {register_space(index), register_address(index)};
  }
  // An address in the program: one word, or segmented one or two.
  struct ProgramAddress {
    std::uint16_t segment_word = 0; // as it stands, or the program counter's in non-segmented mode
    std::uint16_t offset = 0;
    bool is_long = false;
  };
  ProgramAddress fetch_address();
  // The same for an operand of the direct mode, or with a register the indexed one, with what the clocks of the
  // segmented forms and the index add.
  ProgramAddress fetch_operand_address(unsigned index);
  // The operand of the indirect mode or of the direct and indexed ones; adds the clocks, which are given for an
  // instruction in non-segmented code.
  Operand memory_operand(unsigned mode, unsigned index, int indirect_cycles, int direct_cycles);
  // Base address and base index mode: a register and either a word of the program or another register.
  Operand based_operand(unsigned index, std::uint16_t displacement) const {
    return {register_space(index), offset_by(register_address(index), displacement)};
  }

  // ---- the bus ----
  std::uint16_t fetch_word() {
    const std::uint16_t value = link_.read_word(Z8000Space::Program, program_counter());
    program_offset_ = static_cast<std::uint16_t>(program_offset_ + 2);
    return value;
  }
  std::uint32_t fetch_long() {
    const std::uint32_t high = fetch_word();
    return high << 16 | fetch_word();
  }
  template <class Value>
  Value read(const Operand& operand);
  template <class Value>
  void write(const Operand& operand, Value value);
  template <class Value>
  Value input(std::uint16_t port, bool special);
  template <class Value>
  void output(std::uint16_t port, bool special, Value value);
  template <class Value>
  [[nodiscard]] Value get(unsigned index) const;
  template <class Value>
  void set(unsigned index, Value value);
  template <class Value>
  void push(unsigned index, Value value);
  template <class Value>
  Value pop(unsigned index);
  void push_program_counter();
  void pop_program_counter();
  // A program counter from memory or a register pair.
  void set_long_program_counter(std::uint32_t target) {
    program_segment_ = static_cast<std::uint16_t>((target >> 16) & 0xFF00);
    program_offset_ = static_cast<std::uint16_t>(target);
  }

  // ---- jumps ----
  void jump_to_register(unsigned index);
  void jump_to(const ProgramAddress& address, std::uint16_t index);
  void jump_relative(int distance) { program_offset_ = static_cast<std::uint16_t>(program_offset_ + distance); }

  // ---- traps and interrupts: the program status area's entries ----
  enum Entry : unsigned {
    kExtendedInstruction = 0x08,
    kPrivilegedInstruction = 0x10,
    kSystemCall = 0x18,
    kSegmentTrap = 0x20,
    kNonMaskable = 0x28,
    kNonVectored = 0x30,
    kVectored = 0x38,
    kVectorTable = 0x3C,
  };
  void enter(Entry entry, std::uint16_t identifier);
  bool take_interrupt();
  // False, with the trap taken, if the program isn't in system mode.
  bool privileged();

  // ---- instructions ----
  void execute();
  void execute_common(unsigned mode);
  template <class Value>
  void arithmetic(unsigned operation, unsigned mode);
  void long_operation(unsigned operation, unsigned mode);
  template <class Value>
  void single_operand(unsigned mode);
  template <class Value>
  void bit_operation(unsigned operation, unsigned mode);
  template <class Value>
  void count_operation(bool down, unsigned mode);
  template <class Value>
  void push_operation(unsigned mode);
  template <class Value>
  void pop_operation(unsigned mode);
  void multiple_operation(unsigned mode);
  void extended_instruction();
  void jump_operation(unsigned mode);
  void call_operation(unsigned mode);
  template <class Value>
  void flag_operation(unsigned operation, unsigned index);
  template <class Value>
  void store_or_test(unsigned mode);
  void execute_indirect_only();
  void execute_direct_only();
  void execute_register_only();
  void execute_short();
  template <class Value>
  void load_based(bool indexed, bool store);
  void load_address(bool indexed);
  template <class Value>
  void port_operation();
  template <class Value>
  void shift_operation();
  template <class Value>
  void block_operation();
  void translate_operation();
  void control_operation();
  void multi_micro_operation();
  void load_program_status(const Operand& operand);
  template <class Value>
  void exchange(unsigned mode);
  // The clocks of a repeating instruction: some to start and some each turn.
  void add_block_cycles(int each_turn) {
    constexpr int kStart = 11;
    cycles_ += (resumed_ ? 0 : kStart) + each_turn;
  }
  // Counts down; true, with the overflow flag, at zero.
  bool count_down(unsigned index) {
    const auto left = static_cast<std::uint16_t>(word_register(index) - 1);
    set_word_register(index, left);
    set_flag(kParityOverflow, left == 0);
    return left == 0;
  }
  void repeat() {
    program_offset_ = static_cast<std::uint16_t>(program_offset_ - 4);
    repeating_ = true;
  }

  // The opcode's two register fields: an address, an index or a source, and mostly the other operand.
  [[nodiscard]] unsigned high_field() const { return (opcode_ >> 4) & 15; }
  [[nodiscard]] unsigned low_field() const { return opcode_ & 15; }

  Link& link_;
  std::int64_t cycles_ = 0;
  std::uint16_t opcode_ = 0;
  std::uint16_t program_segment_ = 0;
  std::uint16_t program_offset_ = 0;
  std::uint16_t program_status_segment_ = 0;
  std::uint16_t program_status_offset_ = 0;
  std::uint16_t refresh_ = 0;
  bool halted_ = false;
  bool repeating_ = false; // in the middle of a repeating instruction, which starts again after each turn
  bool resumed_ = false;   // the instruction being executed is another turn
  bool nmi_line_ = false;
  bool nmi_pending_ = false;
  bool segment_trap_line_ = false;
  bool vectored_line_ = false;
  bool non_vectored_line_ = false;
  bool multi_micro_in_ = false;
  bool multi_micro_out_ = false;
};

} // namespace vitrine::devices

#include "devices/cpu/z8000/z8001.inl"
