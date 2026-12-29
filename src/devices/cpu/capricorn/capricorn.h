// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:F. Ulivi
// Derived from: MAME @ db241df3f0
//               src/devices/cpu/capricorn/capricorn.cpp (the instructions, their flags, their times and the
// interrupt's sequence)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew as a C++ class template over
// the machine's bus (no virtual calls), an instruction at a time, with savestates in Vitrine's archive.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Hewlett-Packard's Capricorn (1MB1), the processor of the Series 80: the HP-85, 83, 86 and 87.
//
// It has 64 registers of 8 bits, R0 to R77 in octal, and two pointers that say which of them an instruction works
// on: DRP, the data register, and ARP, the address register. An instruction is one byte whose operands are whatever
// the pointers were last set to, so a program is full of ARP and DRP instructions. A "multi-byte" instruction (the
// opcode's bit 0) works from the register DRP names up to the next boundary: registers below R40 pair into words of
// 16 bits, those from R40 up group into eights. R4/R5 are the program counter, R6/R7 the return stack's pointer
// (which grows upwards), R2/R3 the scratch of the indexed modes, and R0 a pointer that ARP R* and DRP R* load.
// Arithmetic is binary or, after BCD, decimal; E is a nibble that the decimal shifts pass digits through.
//
// A memory access begins with the address (the LMA cycle) and then moves bytes one after another, the address counting
// up in the memory but not in the peripheral chips: a chip that is given several bytes at one address (a timer's
// four, the CRT's two) calls flatten_burst() from its handler, which also says which byte of the burst this is.
// The HP-86's memory controller listens to the bursts' starts and to the opcodes as well: an address read from its
// own registers turns the next burst into one through its pointers.
//
// Link is the machine's bus, called directly (no virtual dispatch):
//
//   void instruction_start(std::uint16_t pc, bool interrupt);  // before each opcode's fetch
//   void opcode_fetched(std::uint8_t opcode);                  // each instruction's first byte
//   void burst_start(bool address_read);  // a burst begins in memory; true when it fetches an address (LMARD)
//   std::uint8_t read(std::uint16_t address);
//   void write(std::uint16_t address, std::uint8_t value);
//   std::uint8_t interrupt_vector();  // the interrupt's acknowledge: the address of the vector to take
//
// Times are in the processor's clock cycles (613 kHz in the HP-85). Written from HP's HP-83/85 Assembler ROM manual
// (00085-90444), US patent 4,424,563 and MAME's emulation, whose cycle counts these are.
template <class Link>
class Capricorn {
public:
  explicit Capricorn(Link& link) : link_(link) {}

  std::array<std::uint8_t, 64> R{}; // R0 to R77 (octal)
  std::uint8_t ARP = 0;             // 6 bits
  std::uint8_t DRP = 0;             // 6 bits
  std::uint8_t E = 0;               // 4 bits
  std::uint16_t flags = 0;

  static constexpr std::uint16_t kDecimal = 0x001;   // DCM: arithmetic is BCD
  static constexpr std::uint16_t kCarry = 0x002;     // CY
  static constexpr std::uint16_t kOverflow = 0x004;  // OVF
  static constexpr std::uint16_t kLsb = 0x008;       // the result's lowest bit
  static constexpr std::uint16_t kMsb = 0x010;       // the result's highest bit
  static constexpr std::uint16_t kZero = 0x020;      // Z
  static constexpr std::uint16_t kLeftZero = 0x040;  // LDZ: the leftmost digit is zero
  static constexpr std::uint16_t kRightZero = 0x080; // RDZ: the rightmost digit is zero

  static constexpr unsigned kBankPointer = 0;  // R0
  static constexpr unsigned kIndexScratch = 2; // R2/R3
  static constexpr unsigned kPc = 4;           // R4/R5
  static constexpr unsigned kSp = 6;           // R6/R7

  [[nodiscard]] std::uint16_t pc() const { return word(kPc); }
  void set_pc(std::uint16_t address) { set_word(kPc, address); }
  [[nodiscard]] std::uint16_t sp() const { return word(kSp); }
  [[nodiscard]] std::int64_t cycles() const { return total_cycles_; }

  // Power on and the reset line are the same: everything cleared, and the program counter from the vector at 0.
  void reset() {
    R.fill(0);
    ARP = 0;
    DRP = 0;
    E = 0;
    flags = 0;
    irl_ = false;
    flatten_ = false;
    burst_start_ = 0;
    burst_now_ = 0;
    vector_to_pc(0);
  }

  // The IRL line, a level: an interrupt is taken before the next instruction while it is up.
  void set_irl(bool level) { irl_ = level; }
  [[nodiscard]] bool irl() const { return irl_; }

  // For a peripheral's handler: the rest of this burst stays at its first address. Returns which byte of the burst
  // is being moved (0 for the first).
  std::uint8_t flatten_burst() {
    flatten_ = true;
    return static_cast<std::uint8_t>(burst_now_ - burst_start_);
  }

  // Runs one instruction, or takes the interrupt, and returns its cycles.
  int step() {
    spent_ = 0;
    if (irl_) {
      take_interrupt();
    } else {
      const std::uint16_t at = pc();
      link_.instruction_start(at, interrupted_);
      interrupted_ = false;
      start_burst(at);
      const std::uint8_t opcode = read_memory(at);
      link_.opcode_fetched(opcode);
      execute(opcode);
      offset_pc(1);
    }
    total_cycles_ += spent_;
    return spent_;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("capricorn", 1, [&] {
      archive.sync_array("r", std::span(R));
      archive.sync("arp", ARP);
      archive.sync("drp", DRP);
      archive.sync("e", E);
      archive.sync("flags", flags);
      archive.sync("irl", irl_);
      archive.sync("interrupted", interrupted_);
      archive.sync("flatten", flatten_);
      archive.sync("burst_start", burst_start_);
      archive.sync("burst_now", burst_now_);
      archive.sync("total_cycles", total_cycles_);
    });
  }

private:
  // An operand's place: a memory address, or with kRegister a register's number.
  using Place = std::uint32_t;
  static constexpr Place kRegister = 1u << 17;
  static constexpr std::uint8_t kPointerMask = 0x3F;
  static constexpr std::uint8_t kEMask = 0x0F;
  static constexpr int kInterruptCycles = 9; // the microcode's states 31-15-26-13-23-22-30-16-20 (the patent)

  [[nodiscard]] std::uint16_t word(unsigned index) const {
    return static_cast<std::uint16_t>(R[index] | R[index + 1] << 8);
  }
  void set_word(unsigned index, std::uint16_t value) {
    R[index] = static_cast<std::uint8_t>(value);
    R[index + 1] = static_cast<std::uint8_t>(value >> 8);
  }
  [[nodiscard]] bool flag(std::uint16_t mask) const { return (flags & mask) != 0; }
  void set_flag(std::uint16_t mask, bool on) {
    flags = static_cast<std::uint16_t>(on ? (flags | mask) : (flags & ~mask));
  }

  // ---- the bus: a burst is an address and then bytes ----
  void start_burst(Place place, bool address_read = false) {
    flatten_ = false;
    if ((place & kRegister) == 0) {
      burst_start_ = static_cast<std::uint16_t>(place);
      link_.burst_start(address_read);
    }
  }
  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) {
    burst_now_ = address;
    return link_.read(flatten_ ? burst_start_ : address);
  }
  [[nodiscard]] std::uint8_t read_next(Place& place) {
    std::uint8_t value = 0;
    if ((place & kRegister) != 0) {
      value = R[place & kPointerMask];
    } else {
      value = read_memory(static_cast<std::uint16_t>(place));
    }
    ++place;
    return value;
  }
  void write_next(Place& place, std::uint8_t value) {
    if ((place & kRegister) != 0) {
      R[place & kPointerMask] = value;
    } else {
      burst_now_ = static_cast<std::uint16_t>(place);
      link_.write(flatten_ ? burst_start_ : burst_now_, value);
    }
    ++place;
  }
  // A word read from memory is an address on its way to the address latch, but for an index's base.
  [[nodiscard]] std::uint16_t read_word(Place place, bool address_read = true) {
    start_burst(place, address_read);
    const std::uint8_t low = read_next(place);
    const std::uint8_t high = read_next(place);
    return static_cast<std::uint16_t>(low | high << 8);
  }
  void write_word(Place place, std::uint16_t value) {
    start_burst(place);
    write_next(place, static_cast<std::uint8_t>(value));
    write_next(place, static_cast<std::uint8_t>(value >> 8));
  }

  // Steps the program counter and returns it.
  std::uint16_t offset_pc(std::uint16_t offset) {
    const auto next = static_cast<std::uint16_t>(pc() + offset);
    set_pc(next);
    return next;
  }
  void vector_to_pc(std::uint8_t vector) { set_pc(read_word(vector)); }

  void jump_if(bool condition) {
    spent_ += 4;
    const std::uint16_t at = offset_pc(1);
    start_burst(at);
    const std::uint8_t displacement = read_memory(at);
    if (condition) {
      spent_ += 1;
      offset_pc(static_cast<std::uint16_t>(static_cast<std::int8_t>(displacement)));
    }
  }

  // Where a multi-byte instruction ends: registers pair below R40 and group in eights from there.
  [[nodiscard]] unsigned lower_boundary() const { return (DRP & 0x20) != 0 ? (DRP & ~7u) : (DRP & ~1u); }
  [[nodiscard]] unsigned upper_boundary() const { return (DRP & 0x20) != 0 ? (DRP | 7u) : (DRP | 1u); }
  [[nodiscard]] unsigned last_register(bool multibyte) const { return multibyte ? upper_boundary() : DRP; }

  // ---- addressing modes ----
  [[nodiscard]] Place register_immediate() const { return static_cast<Place>(ARP) | kRegister; }
  // The literal follows the opcode: as many bytes as the instruction moves.
  [[nodiscard]] Place literal_immediate(bool multibyte) {
    const Place place = offset_pc(1);
    if (multibyte) {
      offset_pc(static_cast<std::uint16_t>(upper_boundary() - DRP));
    }
    return place;
  }
  [[nodiscard]] Place register_direct() {
    spent_ += 1;
    return read_word(register_immediate());
  }
  [[nodiscard]] Place literal_direct() {
    spent_ += 1;
    const Place place = read_word(offset_pc(1));
    offset_pc(1);
    return place;
  }
  [[nodiscard]] Place register_indirect() {
    spent_ += 3;
    return read_word(read_word(register_immediate()));
  }
  // The base follows the opcode and the address register's word is added; the sum is left in R2/R3.
  [[nodiscard]] Place indexed_direct() {
    spent_ += 3;
    const auto sum = static_cast<std::uint16_t>(read_word(offset_pc(1), false) + read_word(register_immediate()));
    offset_pc(1);
    set_word(kIndexScratch, sum);
    return sum;
  }
  // JSB's indexed mode is the same without the scratch.
  [[nodiscard]] Place indexed_subroutine() {
    spent_ += 3;
    const auto sum = static_cast<std::uint16_t>(read_word(offset_pc(1)) + read_word(register_immediate()));
    offset_pc(1);
    return sum;
  }
  [[nodiscard]] Place literal_indirect() {
    spent_ += 3;
    const Place place = read_word(read_word(offset_pc(1)));
    offset_pc(1);
    return place;
  }
  [[nodiscard]] Place indexed_indirect() {
    spent_ += 5;
    const auto sum = static_cast<std::uint16_t>(read_word(offset_pc(1), false) + read_word(register_immediate()));
    offset_pc(1);
    set_word(kIndexScratch, sum);
    return read_word(sum);
  }

  // ---- decimal digits: what the adder gives for digits above 9 is the hardware's own ----
  [[nodiscard]] static std::uint8_t low_digit(std::uint8_t value) { return static_cast<std::uint8_t>(value & 0x0F); }
  [[nodiscard]] static std::uint8_t high_digit(std::uint8_t value) { return static_cast<std::uint8_t>(value >> 4); }
  [[nodiscard]] static std::uint8_t add_digits(std::uint8_t first, std::uint8_t second, bool& carry) {
    if (first > 9) {
      first = static_cast<std::uint8_t>(first - 8);
    }
    auto sum = static_cast<std::uint8_t>(first + second + (carry ? 1 : 0));
    carry = sum > 9;
    if (carry) {
      sum = static_cast<std::uint8_t>(sum - 10);
    }
    return sum;
  }
  [[nodiscard]] static std::uint8_t add_decimal(std::uint8_t first, std::uint8_t second, bool& carry) {
    const std::uint8_t right = add_digits(low_digit(first), low_digit(second), carry);
    const std::uint8_t left = add_digits(high_digit(first), high_digit(second), carry);
    return static_cast<std::uint8_t>(left << 4 | right);
  }
  [[nodiscard]] static std::uint8_t subtract_digits(std::uint8_t first, std::uint8_t second, bool& carry) {
    int difference = first + (9 - second) + (carry ? 1 : 0);
    carry = false;
    if (difference < 0) {
      difference += 8;
    } else if (difference >= 10) {
      difference -= 10;
      carry = true;
    }
    return static_cast<std::uint8_t>(difference);
  }
  [[nodiscard]] static std::uint8_t subtract_decimal(std::uint8_t first, std::uint8_t second, bool& carry) {
    const std::uint8_t right = subtract_digits(low_digit(first), low_digit(second), carry);
    const std::uint8_t left = subtract_digits(high_digit(first), high_digit(second), carry);
    return static_cast<std::uint8_t>(left << 4 | right);
  }

  // ---- the flags of a result of one or more bytes ----
  // Z is set before and cleared by any byte that isn't zero; LSB and RDZ come from the lowest byte, MSB and LDZ from
  // the highest.
  void begin_result() { flags |= kZero; }
  void flags_low_end(std::uint8_t value) {
    set_flag(kRightZero, (value & 0x0F) == 0);
    set_flag(kLsb, (value & 0x01) != 0);
  }
  void flags_high_end(std::uint8_t value) {
    set_flag(kLeftZero, (value & 0xF0) == 0);
    set_flag(kMsb, (value & 0x80) != 0);
  }
  // A byte of an instruction that goes from the low register up.
  void result_upwards(std::uint8_t value, bool first) {
    if (first) {
      flags_low_end(value);
    }
    flags_high_end(value);
    if (value != 0) {
      flags &= static_cast<std::uint16_t>(~kZero);
    }
  }
  // A byte of a right shift, which goes from the high register down.
  void result_downwards(std::uint8_t value, bool first) {
    if (first) {
      flags_high_end(value);
    }
    flags_low_end(value);
    if (value != 0) {
      flags &= static_cast<std::uint16_t>(~kZero);
    }
  }
  void clear_carry_and_overflow() { flags &= static_cast<std::uint16_t>(~(kCarry | kOverflow)); }
  void set_carry_and_overflow(bool carry, bool overflow) {
    set_flag(kCarry, carry);
    set_flag(kOverflow, overflow);
  }

  // ---- instructions with an operand somewhere ----
  enum class Logic { And, Or, Xor };
  void logic(Logic operation, Place place, bool multibyte) {
    spent_ += 4;
    clear_carry_and_overflow();
    start_burst(place);
    begin_result();
    const unsigned last = last_register(multibyte);
    for (unsigned index = DRP; index <= last; ++index) {
      spent_ += 1;
      const std::uint8_t operand = read_next(place);
      std::uint8_t value = R[index];
      switch (operation) {
      case Logic::And:
        value = static_cast<std::uint8_t>(value & operand);
        break;
      case Logic::Or:
        value = static_cast<std::uint8_t>(value | operand);
        break;
      case Logic::Xor:
        value = static_cast<std::uint8_t>(value ^ operand);
        break;
      }
      R[index] = value;
      result_upwards(value, index == DRP);
    }
  }
  void load(Place place, bool multibyte) {
    spent_ += 4;
    clear_carry_and_overflow();
    start_burst(place);
    begin_result();
    const unsigned last = last_register(multibyte);
    for (unsigned index = DRP; index <= last; ++index) {
      spent_ += 1;
      const std::uint8_t value = read_next(place);
      R[index] = value;
      result_upwards(value, index == DRP);
    }
  }
  void store(Place place, bool multibyte) {
    spent_ += 4;
    clear_carry_and_overflow();
    start_burst(place);
    begin_result();
    const unsigned last = last_register(multibyte);
    for (unsigned index = DRP; index <= last; ++index) {
      spent_ += 1;
      const std::uint8_t value = R[index];
      write_next(place, value);
      result_upwards(value, index == DRP);
    }
  }
  // AD; and SB and CM, which add the operand's complement with a carry in. CM keeps only the flags.
  void add(Place place, bool multibyte, bool subtract, bool keep) {
    spent_ += 4;
    bool carry = subtract;
    bool overflow = false;
    start_burst(place);
    begin_result();
    const unsigned last = last_register(multibyte);
    for (unsigned index = DRP; index <= last; ++index) {
      spent_ += 1;
      const std::uint8_t first = R[index];
      std::uint8_t second = read_next(place);
      std::uint8_t value = 0;
      if (flag(kDecimal)) {
        value = subtract ? subtract_decimal(first, second, carry) : add_decimal(first, second, carry);
      } else {
        if (subtract) {
          second = static_cast<std::uint8_t>(~second);
        }
        const unsigned sum = static_cast<unsigned>(first) + second + (carry ? 1u : 0u);
        carry = (sum & 0x100) != 0;
        overflow = (((sum ^ first) & (sum ^ second)) & 0x80) != 0;
        value = static_cast<std::uint8_t>(sum);
      }
      if (keep) {
        R[index] = value;
      }
      result_upwards(value, index == DRP);
    }
    set_carry_and_overflow(carry, overflow);
  }

  // ---- instructions on the data register alone ----
  enum class Unary { Increment, Decrement, TwosComplement, NinesComplement, Test, Clear };
  void unary(Unary operation, bool multibyte) {
    spent_ += 4;
    bool carry = operation == Unary::Increment || operation == Unary::TwosComplement;
    bool overflow = false;
    const bool arithmetic =
        operation == Unary::Increment || operation == Unary::Decrement || operation == Unary::TwosComplement;
    if (!arithmetic) {
      clear_carry_and_overflow();
    }
    begin_result();
    const unsigned last = last_register(multibyte);
    for (unsigned index = DRP; index <= last; ++index) {
      spent_ += 1;
      const std::uint8_t operand = R[index];
      std::uint8_t value = operand;
      switch (operation) {
      case Unary::Increment:
        if (flag(kDecimal)) {
          value = add_decimal(operand, 0, carry);
        } else {
          const unsigned sum = static_cast<unsigned>(operand) + (carry ? 1u : 0u);
          carry = (sum & 0x100) != 0;
          overflow = ((sum & ~static_cast<unsigned>(operand)) & 0x80) != 0; // a positive number became negative
          value = static_cast<std::uint8_t>(sum);
        }
        break;
      case Unary::Decrement:
        if (flag(kDecimal)) {
          value = subtract_decimal(operand, 0, carry);
        } else {
          const unsigned sum = static_cast<unsigned>(operand) + 0xFFu + (carry ? 1u : 0u);
          carry = (sum & 0x100) != 0;
          overflow = ((~sum & static_cast<unsigned>(operand)) & 0x80) != 0; // a negative number became positive
          value = static_cast<std::uint8_t>(sum);
        }
        break;
      case Unary::TwosComplement:
        if (flag(kDecimal)) {
          value = subtract_decimal(0, operand, carry);
        } else {
          const auto inverted = static_cast<std::uint8_t>(~operand);
          const unsigned sum = static_cast<unsigned>(inverted) + (carry ? 1u : 0u);
          carry = (sum & 0x100) != 0;
          overflow = ((sum & ~static_cast<unsigned>(inverted)) & 0x80) != 0;
          value = static_cast<std::uint8_t>(sum);
        }
        break;
      case Unary::NinesComplement:
        if (flag(kDecimal)) {
          bool no_carry = false;
          value = subtract_decimal(0, operand, no_carry);
        } else {
          value = static_cast<std::uint8_t>(~operand);
        }
        break;
      case Unary::Test:
        break;
      case Unary::Clear:
        value = 0;
        break;
      }
      R[index] = value;
      result_upwards(value, index == DRP);
    }
    if (arithmetic) {
      set_carry_and_overflow(carry, overflow);
    }
  }
  // EL and LL: a bit to the left through the carry, or in decimal a digit to the left through E. LL shifts a zero in.
  void shift_left(bool multibyte, bool logical) {
    if (logical) {
      if (flag(kDecimal)) {
        E = 0;
      } else {
        flags &= static_cast<std::uint16_t>(~kCarry);
      }
    }
    spent_ += 4;
    bool carry = flag(kCarry);
    bool overflow = false;
    begin_result();
    const unsigned last = last_register(multibyte);
    for (unsigned index = DRP; index <= last; ++index) {
      spent_ += 1;
      const std::uint8_t operand = R[index];
      std::uint8_t value = 0;
      if (flag(kDecimal)) {
        value = static_cast<std::uint8_t>(operand << 4 | E);
        E = static_cast<std::uint8_t>((operand >> 4) & kEMask);
        carry = false;
      } else {
        value = static_cast<std::uint8_t>((operand << 1) + (carry ? 1 : 0));
        overflow = ((value ^ operand) & 0x80) != 0;
        carry = (operand & 0x80) != 0;
      }
      R[index] = value;
      result_upwards(value, index == DRP);
    }
    set_carry_and_overflow(carry, overflow);
  }
  // ER and LR, from the high register down.
  void shift_right(bool multibyte, bool logical) {
    if (logical) {
      if (flag(kDecimal)) {
        E = 0;
      } else {
        flags &= static_cast<std::uint16_t>(~kCarry);
      }
    }
    spent_ += 4;
    bool carry = flag(kCarry);
    flags &= static_cast<std::uint16_t>(~kOverflow);
    begin_result();
    const int first = static_cast<int>(DRP);
    const int last = static_cast<int>(multibyte ? lower_boundary() : DRP);
    for (int index = first; index >= last; --index) {
      spent_ += 1;
      const std::uint8_t operand = R[static_cast<unsigned>(index)];
      std::uint8_t value = 0;
      if (flag(kDecimal)) {
        value = static_cast<std::uint8_t>(operand >> 4 | E << 4);
        E = static_cast<std::uint8_t>(operand & kEMask);
        carry = false;
      } else {
        value = static_cast<std::uint8_t>(operand >> 1 | (carry ? 0x80 : 0));
        carry = (operand & 0x01) != 0;
      }
      R[static_cast<unsigned>(index)] = value;
      result_downwards(value, index == first);
    }
    set_flag(kCarry, carry);
  }

  // ---- the stacks ----
  // SAD: the pointers and the flags, three bytes on the return stack.
  void save_status() {
    spent_ += 8;
    const std::uint16_t top = sp();
    set_word(kSp, static_cast<std::uint16_t>(top + 3));
    Place place = top;
    start_burst(place);
    write_next(place, static_cast<std::uint8_t>(ARP | (flag(kCarry) ? 0x40 : 0) | (flag(kOverflow) ? 0x80 : 0)));
    write_next(place, static_cast<std::uint8_t>(DRP | (flag(kDecimal) ? 0x40 : 0) | (flag(kOverflow) ? 0x80 : 0)));
    write_next(place, static_cast<std::uint8_t>((flag(kLsb) ? 0x01 : 0) | (flag(kRightZero) ? 0 : 0x02) |
                                                (flag(kZero) ? 0 : 0x04) | (flag(kLeftZero) ? 0 : 0x40) |
                                                (flag(kMsb) ? 0x80 : 0)));
  }
  // PAD takes them back.
  void restore_status() {
    spent_ += 8;
    const auto top = static_cast<std::uint16_t>(sp() - 3);
    set_word(kSp, top);
    Place place = top;
    start_burst(place);
    std::uint8_t value = read_next(place);
    ARP = static_cast<std::uint8_t>(value & kPointerMask);
    set_flag(kCarry, (value & 0x40) != 0);
    value = read_next(place);
    DRP = static_cast<std::uint8_t>(value & kPointerMask);
    set_flag(kDecimal, (value & 0x40) != 0);
    set_flag(kOverflow, (value & 0x80) != 0);
    value = read_next(place);
    set_flag(kLsb, (value & 0x01) != 0);
    set_flag(kRightZero, (value & 0x02) == 0);
    set_flag(kZero, (value & 0x04) == 0);
    set_flag(kLeftZero, (value & 0x40) == 0);
    set_flag(kMsb, (value & 0x80) != 0);
  }
  void push_pc() {
    const std::uint16_t top = sp();
    write_word(top, pc());
    set_word(kSp, static_cast<std::uint16_t>(top + 2));
  }
  // The program counter is stepped once more when the instruction ends, so a jump goes to one before its target.
  void subroutine(Place target) {
    spent_ += 8;
    offset_pc(1);
    push_pc();
    set_pc(static_cast<std::uint16_t>(target - 1));
  }
  void return_from_subroutine() {
    spent_ += 5;
    const auto top = static_cast<std::uint16_t>(sp() - 2);
    set_pc(static_cast<std::uint16_t>(read_word(top) - 1));
    set_word(kSp, top);
  }
  // PU and PO: a stack of the address register's own, upwards (+) or downwards (-); direct holds the data, indirect
  // the data's addresses.
  void push_or_pop(bool pop, bool multibyte, bool direct, bool increment) {
    spent_ += 5;
    clear_carry_and_overflow();
    std::uint16_t pointer = read_word(register_immediate());
    Place place = 0;
    if (direct) {
      const auto count = static_cast<std::uint16_t>(multibyte ? upper_boundary() - DRP + 1 : 1);
      if (increment) {
        place = pointer;
        pointer = static_cast<std::uint16_t>(pointer + count);
      } else {
        pointer = static_cast<std::uint16_t>(pointer - count);
        place = pointer;
      }
    } else {
      spent_ += 2;
      if (increment) {
        place = read_word(pointer);
        pointer = static_cast<std::uint16_t>(pointer + 2);
      } else {
        pointer = static_cast<std::uint16_t>(pointer - 2);
        place = read_word(pointer);
      }
    }
    write_word(register_immediate(), pointer);
    start_burst(place);
    begin_result();
    const unsigned last = last_register(multibyte);
    for (unsigned index = DRP; index <= last; ++index) {
      spent_ += 1;
      std::uint8_t value = R[index];
      if (pop) {
        value = read_next(place);
        R[index] = value;
      } else {
        write_next(place, value);
      }
      result_upwards(value, index == DRP);
    }
  }

  void execute(std::uint8_t opcode) {
    if ((opcode & 0xC0) == 0x00) { // ARP n; ARP R* takes it from R0
      spent_ += opcode == 0x01 ? 3 : 2;
      ARP = static_cast<std::uint8_t>((opcode == 0x01 ? R[kBankPointer] : opcode) & kPointerMask);
      return;
    }
    if ((opcode & 0xC0) == 0x40) { // DRP n; DRP R*
      spent_ += opcode == 0x41 ? 3 : 2;
      DRP = static_cast<std::uint8_t>((opcode == 0x41 ? R[kBankPointer] : opcode) & kPointerMask);
      return;
    }
    const bool multibyte = (opcode & 0x01) != 0;
    switch (opcode) {
    case 0x98: // BIN
      spent_ += 4;
      flags &= static_cast<std::uint16_t>(~kDecimal);
      return;
    case 0x99: // BCD
      spent_ += 4;
      flags |= kDecimal;
      return;
    case 0x9A: // SAD
      save_status();
      return;
    case 0x9B: // DCE
      spent_ += 2;
      E = static_cast<std::uint8_t>((E - 1) & kEMask);
      return;
    case 0x9C: // ICE
      spent_ += 2;
      E = static_cast<std::uint8_t>((E + 1) & kEMask);
      return;
    case 0x9D: // CLE
      spent_ += 2;
      E = 0;
      return;
    case 0x9E: // RTN
      return_from_subroutine();
      return;
    case 0x9F: // PAD
      restore_status();
      return;
    case 0xC6: // JSB X
      subroutine(indexed_subroutine());
      return;
    case 0xC7: // ANM, always multi-byte
      logic(Logic::And, register_immediate(), true);
      return;
    case 0xCE: // JSB =
      subroutine(literal_direct());
      return;
    case 0xCF:
      logic(Logic::And, literal_immediate(true), true);
      return;
    case 0xD7:
      logic(Logic::And, literal_direct(), true);
      return;
    case 0xDF:
      logic(Logic::And, register_direct(), true);
      return;
    case 0xF0: // JMP
      jump_if(true);
      return;
    case 0xF1: // JNO
      jump_if(!flag(kOverflow));
      return;
    case 0xF2: // JOD
      jump_if(flag(kLsb));
      return;
    case 0xF3: // JEV
      jump_if(!flag(kLsb));
      return;
    case 0xF4: // JNG
      jump_if(flag(kOverflow) != flag(kMsb));
      return;
    case 0xF5: // JPS
      jump_if(flag(kOverflow) == flag(kMsb));
      return;
    case 0xF6: // JNZ
      jump_if(!flag(kZero));
      return;
    case 0xF7: // JZR
      jump_if(flag(kZero));
      return;
    case 0xF8: // JEN
      jump_if(E != 0);
      return;
    case 0xF9: // JEZ
      jump_if(E == 0);
      return;
    case 0xFA: // JNC
      jump_if(!flag(kCarry));
      return;
    case 0xFB: // JCY
      jump_if(flag(kCarry));
      return;
    case 0xFC: // JLZ
      jump_if(flag(kLeftZero));
      return;
    case 0xFD: // JLN
      jump_if(!flag(kLeftZero));
      return;
    case 0xFE: // JRZ
      jump_if(flag(kRightZero));
      return;
    case 0xFF: // JRN
      jump_if(!flag(kRightZero));
      return;
    default:
      break;
    }
    switch (opcode & 0xFE) {
    case 0x80: // EL
      shift_left(multibyte, false);
      return;
    case 0x82: // ER
      shift_right(multibyte, false);
      return;
    case 0x84: // LL
      shift_left(multibyte, true);
      return;
    case 0x86: // LR
      shift_right(multibyte, true);
      return;
    case 0x88: // IC
      unary(Unary::Increment, multibyte);
      return;
    case 0x8A: // DC
      unary(Unary::Decrement, multibyte);
      return;
    case 0x8C: // TC
      unary(Unary::TwosComplement, multibyte);
      return;
    case 0x8E: // NC
      unary(Unary::NinesComplement, multibyte);
      return;
    case 0x90: // TS
      unary(Unary::Test, multibyte);
      return;
    case 0x92: // CL
      unary(Unary::Clear, multibyte);
      return;
    case 0x94: // OR
      logic(Logic::Or, register_immediate(), multibyte);
      return;
    case 0x96: // XR
      logic(Logic::Xor, register_immediate(), multibyte);
      return;
    case 0xA0: // LD DR,AR
      load(register_immediate(), multibyte);
      return;
    case 0xA2: // ST DR,AR
      store(register_immediate(), multibyte);
      return;
    case 0xA4: // LDD DR,AR
      load(register_direct(), multibyte);
      return;
    case 0xA6:
      store(register_direct(), multibyte);
      return;
    case 0xA8: // LD DR,=literal
      load(literal_immediate(multibyte), multibyte);
      return;
    case 0xAA:
      store(literal_immediate(multibyte), multibyte);
      return;
    case 0xAC: // LDI DR,AR
      load(register_indirect(), multibyte);
      return;
    case 0xAE:
      store(register_indirect(), multibyte);
      return;
    case 0xB0: // LDD DR,=address
      load(literal_direct(), multibyte);
      return;
    case 0xB2:
      store(literal_direct(), multibyte);
      return;
    case 0xB4: // LDD DR,XAR,address
      load(indexed_direct(), multibyte);
      return;
    case 0xB6:
      store(indexed_direct(), multibyte);
      return;
    case 0xB8: // LDI DR,=address
      load(literal_indirect(), multibyte);
      return;
    case 0xBA:
      store(literal_indirect(), multibyte);
      return;
    case 0xBC: // LDI DR,XAR,address
      load(indexed_indirect(), multibyte);
      return;
    case 0xBE:
      store(indexed_indirect(), multibyte);
      return;
    case 0xC0: // CM
      add(register_immediate(), multibyte, true, false);
      return;
    case 0xC2: // AD
      add(register_immediate(), multibyte, false, true);
      return;
    case 0xC4: // SB
      add(register_immediate(), multibyte, true, true);
      return;
    case 0xC8:
      add(literal_immediate(multibyte), multibyte, true, false);
      return;
    case 0xCA:
      add(literal_immediate(multibyte), multibyte, false, true);
      return;
    case 0xCC:
      add(literal_immediate(multibyte), multibyte, true, true);
      return;
    case 0xD0:
      add(literal_direct(), multibyte, true, false);
      return;
    case 0xD2:
      add(literal_direct(), multibyte, false, true);
      return;
    case 0xD4:
      add(literal_direct(), multibyte, true, true);
      return;
    case 0xD8:
      add(register_direct(), multibyte, true, false);
      return;
    case 0xDA:
      add(register_direct(), multibyte, false, true);
      return;
    case 0xDC:
      add(register_direct(), multibyte, true, true);
      return;
    default:
      break;
    }
    const bool increment = (opcode & 0x02) == 0;
    switch (opcode & 0xFC) {
    case 0xE0: // POD
      push_or_pop(true, multibyte, true, increment);
      return;
    case 0xE4: // PUD
      push_or_pop(false, multibyte, true, increment);
      return;
    case 0xE8: // POI
      push_or_pop(true, multibyte, false, increment);
      return;
    case 0xEC: // PUI
      push_or_pop(false, multibyte, false, increment);
      return;
    default: // D6 and DE, which are no instructions
      spent_ += 2;
      return;
    }
  }

  void take_interrupt() {
    spent_ += kInterruptCycles;
    push_pc();
    vector_to_pc(link_.interrupt_vector());
    interrupted_ = true;
  }

  Link& link_;
  bool irl_ = false;
  bool interrupted_ = false;      // the next instruction is an interrupt routine's first
  bool flatten_ = false;          // the burst's address no longer counts
  std::uint16_t burst_start_ = 0; // the address the burst began at
  std::uint16_t burst_now_ = 0;   // the address the memory would be at
  std::int64_t total_cycles_ = 0;
  int spent_ = 0; // in this step
};

} // namespace vitrine::devices
