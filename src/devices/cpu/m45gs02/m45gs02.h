// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// The 45GS02, the MEGA65's processor: the Commodore 65's 4510 (see devices/cpu/csg4510, which this follows
// instruction for instruction) with a 28-bit address space and three prefixes. Written from the MEGA65 Book's
// appendices "45GS02 Microprocessor" and "45GS02 & 6502 Instruction Sets"; Xemu's cpu65.c (GPL-2.0-or-later) was read
// for which opcodes take which prefix. No code comes from it.
//
// - MAP with X = $0F takes A as the megabyte of the lower half's offset, and with Z = $0F takes Y as the upper
//   half's, instead of setting that half's offset and blocks.
// - NEG NEG ($42 $42) before an instruction makes it work on Q, the 32 bits of A (low), X, Y and Z.
// - NOP ($EA) before an instruction with a (bp),Z operand makes the pointer 32 bits long: a "flat" address.
// - Both prefixes together read or write Q at a flat address. With Q, Z is not added to a pointer, except by LDQ.
// - The prefixes are instructions too and run as such: NEG twice leaves A as it was.
// - A read-modify-write of $D019 writes the old value before the new one, as a 6502 does, so that the C64's way of
//   clearing the video chip's interrupt works (the Book, "Read-Modify-Write Instruction Bug Compatibility").
//
// The processor runs one instruction a step(). Every bus cycle of it goes through the link, which runs the rest of the
// machine up to that cycle and then answers, so I/O is read and written at its own time:
//
//   std::uint8_t cpu_fetch(std::uint16_t address, bool opcode);  // a byte of the program
//   std::uint8_t cpu_read(std::uint16_t address);                // a byte of data (a cycle longer at 40 MHz)
//   void cpu_write(std::uint16_t address, std::uint8_t value);
//   std::uint8_t cpu_read_far(std::uint32_t address);            // 28 bits, past the map
//   void cpu_write_far(std::uint32_t address, std::uint8_t value);
//   void cpu_idle();                                       // a cycle without an access
//   bool cpu_slow() const;                                 // the clock is the C64's or the C128's
//   void cpu_map_changed();                                // MAP has run: see translate()
//   void cpu_instruction(std::uint16_t pc, bool interrupt);  // before an opcode's fetch
//
// At 1 and 2 MHz every instruction lasts as long as on a 6502: while cpu_slow() is true the 6502's own instructions
// have its dead cycles, page crossings and taken branches included, before the access they delay.
template <class Link>
class M45gs02 {
public:
  // The status register's bits. E, set, keeps the stack in one page.
  static constexpr std::uint8_t kCarry = 0x01, kZero = 0x02, kInterrupt = 0x04, kDecimal = 0x08, kBreak = 0x10,
                                kExtendDisable = 0x20, kOverflow = 0x40, kNegative = 0x80;

  explicit M45gs02(Link& link) : link_(link) {}

  std::uint8_t A = 0, X = 0, Y = 0, Z = 0, B = 0;
  std::uint8_t P = kExtendDisable | kInterrupt | kBreak;
  std::uint16_t SP = 0x01FF;
  std::uint16_t PC = 0;

  // RES: the registers as the specification has them, the map off, and the vector fetched by the next step().
  void reset();
  // One instruction, or the entry to an interrupt.
  void step();

  void set_irq(bool asserted) { irq_ = asserted; }
  // A falling edge on NMI.
  void nmi_edge() { nmi_ = true; }
  // MAP has run and no EOM yet: every interrupt waits.
  [[nodiscard]] bool interrupts_inhibited() const { return inhibited_; }

  // ---- the mapper ----
  // Whether the 8K block (0-7) of an address goes through the map.
  [[nodiscard]] bool mapped(std::uint16_t address) const { return (map_enable_ & (1 << (address >> 13))) != 0; }
  // The 28-bit address of a mapped one.
  [[nodiscard]] std::uint32_t translate(std::uint16_t address) const {
    const unsigned half = address >> 15;
    return static_cast<std::uint32_t>(map_megabyte_[half]) << 20 | ((map_offset_[half] + address) & 0xFFFFF);
  }
  // The map as MAP's four registers would set it and as the megabytes are: for a hypervisor and a debugger.
  [[nodiscard]] std::uint8_t map_enable() const { return map_enable_; }
  [[nodiscard]] std::uint32_t map_offset(int half) const { return map_offset_[static_cast<std::size_t>(half)]; }
  [[nodiscard]] std::uint8_t map_megabyte(int half) const { return map_megabyte_[static_cast<std::size_t>(half)]; }
  // Q: A is the lowest byte and Z the highest.
  [[nodiscard]] std::uint32_t q() const {
    return static_cast<std::uint32_t>(A) | static_cast<std::uint32_t>(X) << 8 | static_cast<std::uint32_t>(Y) << 16 |
           static_cast<std::uint32_t>(Z) << 24;
  }

  void sync_state(emu::StateArchive& ar);

private:
  // The opcodes a 6502 has, a word for each sixteen.
  static constexpr std::array<std::uint16_t, 16> k6502Opcodes{0x6763, 0x6363, 0x7773, 0x6363, 0x7763, 0x6363,
                                                              0x7763, 0x6363, 0x7572, 0x2773, 0x7777, 0x7773,
                                                              0x7773, 0x6363, 0x7773, 0x6363};

  // ---- bus cycles ----
  void sample_interrupts() {
    irq_seen_ = irq_;
    nmi_seen_ = nmi_;
  }
  std::uint8_t read(std::uint16_t address) {
    sample_interrupts();
    return link_.cpu_read(address);
  }
  std::uint8_t read_far(std::uint32_t address) {
    sample_interrupts();
    return link_.cpu_read_far(address & kAddressMask);
  }
  void write_far(std::uint32_t address, std::uint8_t value) {
    sample_interrupts();
    link_.cpu_write_far(address & kAddressMask, value);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    sample_interrupts();
    link_.cpu_write(address, value);
  }
  void idle() {
    sample_interrupts();
    link_.cpu_idle();
  }
  std::uint8_t fetch() {
    sample_interrupts();
    return link_.cpu_fetch(PC++, false);
  }
  std::uint16_t fetch_word() {
    const std::uint8_t low = fetch();
    return static_cast<std::uint16_t>(low | fetch() << 8);
  }
  std::uint16_t read_word(std::uint16_t address) {
    const std::uint8_t low = read(address);
    return static_cast<std::uint16_t>(low | read(static_cast<std::uint16_t>(address + 1)) << 8);
  }
  // A dead cycle of the 6502's, for its own instructions at its own speed.
  void dead_cycle() {
    if (is_6502_ && link_.cpu_slow()) {
      idle();
    }
  }
  void dead_cycle_if_crossed(std::uint16_t from, std::uint16_t to) {
    if ((from ^ to) & 0xFF00) {
      dead_cycle();
    }
  }

  // ---- the stack ----
  void push(std::uint8_t value) {
    write(SP, value);
    if (P & kExtendDisable) {
      SP = static_cast<std::uint16_t>((SP & 0xFF00) | ((SP - 1) & 0xFF));
    } else {
      --SP;
    }
  }
  void drop(std::uint8_t count) {
    if (P & kExtendDisable) {
      SP = static_cast<std::uint16_t>((SP & 0xFF00) | ((SP + count) & 0xFF));
    } else {
      SP = static_cast<std::uint16_t>(SP + count);
    }
  }
  std::uint8_t pull() {
    drop(1);
    return read(SP);
  }
  void pull_status() {
    P = static_cast<std::uint8_t>((pull() & ~(kExtendDisable | kBreak)) | (P & kExtendDisable) | kBreak);
  }

  // ---- addressing: the operand's address ----
  enum class Access { Read, Write, Modify };
  [[nodiscard]] std::uint16_t base(std::uint8_t offset) const { return static_cast<std::uint16_t>(B << 8 | offset); }
  std::uint16_t base_page() { return base(fetch()); }
  std::uint16_t base_page_indexed(std::uint8_t index) {
    const auto offset = static_cast<std::uint8_t>(fetch() + index);
    dead_cycle();
    return base(offset);
  }
  std::uint16_t absolute() { return fetch_word(); }
  std::uint16_t indexed(std::uint16_t address, std::uint8_t index, Access access) {
    const auto result = static_cast<std::uint16_t>(address + index);
    if (access == Access::Read) {
      dead_cycle_if_crossed(address, result);
    } else {
      dead_cycle();
    }
    return result;
  }
  std::uint16_t absolute_indexed(std::uint8_t index, Access access) { return indexed(fetch_word(), index, access); }
  std::uint16_t pointer(std::uint8_t offset) {
    const std::uint8_t low = read(base(offset));
    return static_cast<std::uint16_t>(low | read(base(static_cast<std::uint8_t>(offset + 1))) << 8);
  }
  std::uint16_t indirect_x() {
    const auto offset = static_cast<std::uint8_t>(fetch() + X);
    dead_cycle();
    return pointer(offset);
  }
  std::uint16_t indirect_y(Access access) { return indexed(pointer(fetch()), Y, access); }
  std::uint16_t indirect_z() { return static_cast<std::uint16_t>(pointer(fetch()) + Z); }
  // (d,SP),Y: a pointer in the stack.
  std::uint16_t stack_indirect_y() {
    const std::uint8_t offset = fetch();
    idle();
    const auto at = [&](unsigned n) {
      return static_cast<std::uint16_t>((P & kExtendDisable) != 0 ? (SP & 0xFF00) | ((SP + offset + n) & 0xFF)
                                                                  : SP + offset + n);
    };
    const std::uint8_t low = read(at(0));
    return static_cast<std::uint16_t>((low | read(at(1)) << 8) + Y);
  }

  // ---- operations ----
  void set_flag(std::uint8_t flag, bool on) { P = static_cast<std::uint8_t>(on ? P | flag : P & ~flag); }
  void set_nz(std::uint8_t value) {
    set_flag(kZero, value == 0);
    set_flag(kNegative, (value & 0x80) != 0);
  }
  void set_nz_word(std::uint16_t value) {
    set_flag(kZero, value == 0);
    set_flag(kNegative, (value & 0x8000) != 0);
  }
  void load(std::uint8_t& target, std::uint8_t value) {
    target = value;
    set_nz(value);
  }
  void add(std::uint8_t value);
  void subtract(std::uint8_t value);
  void compare(std::uint8_t target, std::uint8_t value) {
    set_flag(kCarry, target >= value);
    set_nz(static_cast<std::uint8_t>(target - value));
  }
  void test_bits(std::uint8_t value) {
    set_flag(kZero, (A & value) == 0);
    set_flag(kNegative, (value & 0x80) != 0);
    set_flag(kOverflow, (value & 0x40) != 0);
  }
  // The eight operations of A of the "01" column, by the opcode's top three bits (4, STA, has its own path).
  void accumulator(int operation, std::uint8_t value) {
    switch (operation) {
    case 0: load(A, static_cast<std::uint8_t>(A | value)); break;
    case 1: load(A, static_cast<std::uint8_t>(A & value)); break;
    case 2: load(A, static_cast<std::uint8_t>(A ^ value)); break;
    case 3: add(value); break;
    case 5: load(A, value); break;
    case 6: compare(A, value); break;
    default: subtract(value); break;
    }
  }
  // The shifts, INC and DEC, by the opcode's top three bits.
  [[nodiscard]] std::uint8_t modified(int operation, std::uint8_t value) {
    const bool carry = (P & kCarry) != 0;
    std::uint8_t result = value;
    switch (operation) {
    case 0:  // ASL
      set_flag(kCarry, (value & 0x80) != 0);
      result = static_cast<std::uint8_t>(value << 1);
      break;
    case 1:  // ROL
      set_flag(kCarry, (value & 0x80) != 0);
      result = static_cast<std::uint8_t>(value << 1 | (carry ? 1 : 0));
      break;
    case 2:  // LSR
      set_flag(kCarry, (value & 0x01) != 0);
      result = static_cast<std::uint8_t>(value >> 1);
      break;
    case 3:  // ROR
      set_flag(kCarry, (value & 0x01) != 0);
      result = static_cast<std::uint8_t>(value >> 1 | (carry ? 0x80 : 0));
      break;
    case 6: result = static_cast<std::uint8_t>(value - 1); break;  // DEC
    default: result = static_cast<std::uint8_t>(value + 1); break;  // INC
    }
    set_nz(result);
    return result;
  }
  void modify(int operation, std::uint16_t address) {
    const std::uint8_t value = read(address);
    if (address == kVicInterrupts) {
      write(address, value);  // the 6502's dummy write, kept for this register alone
    } else {
      dead_cycle();
    }
    write(address, modified(operation, value));
  }
  [[nodiscard]] std::uint8_t shifted_right_signed(std::uint8_t value) {
    set_flag(kCarry, (value & 0x01) != 0);
    const auto result = static_cast<std::uint8_t>(value >> 1 | (value & 0x80));
    set_nz(result);
    return result;
  }
  void shift_right_signed_at(std::uint16_t address) { write(address, shifted_right_signed(read(address))); }
  void test_and_change(std::uint16_t address, bool set) {
    const std::uint8_t value = read(address);
    set_flag(kZero, (A & value) == 0);
    write(address, static_cast<std::uint8_t>(set ? value | A : value & ~A));
  }
  void shift_word(std::uint16_t address, bool through_carry) {
    const std::uint16_t value = read_word(address);
    const auto result = static_cast<std::uint16_t>(value << 1 | (through_carry && (P & kCarry) != 0 ? 1 : 0));
    set_flag(kCarry, (value & 0x8000) != 0);
    set_nz_word(result);
    write(address, static_cast<std::uint8_t>(result));
    write(static_cast<std::uint16_t>(address + 1), static_cast<std::uint8_t>(result >> 8));
  }
  void step_word(std::uint8_t offset, int change) {
    const auto result = static_cast<std::uint16_t>(pointer(offset) + change);
    set_nz_word(result);
    write(base(offset), static_cast<std::uint8_t>(result));
    write(base(static_cast<std::uint8_t>(offset + 1)), static_cast<std::uint8_t>(result >> 8));
  }
  // PHW: the low byte goes first, the other way round from a return address (BASIC 10 depends on it).
  void push_word(std::uint16_t value) {
    push(static_cast<std::uint8_t>(value));
    push(static_cast<std::uint8_t>(value >> 8));
  }
  void push_register(std::uint8_t value) {
    idle();
    push(value);
  }
  [[nodiscard]] std::uint8_t pull_register() {
    idle();
    dead_cycle();
    return pull();
  }

  void branch(bool taken) {
    const auto offset = static_cast<std::int8_t>(fetch());
    if (taken) {
      const auto target = static_cast<std::uint16_t>(PC + offset);
      dead_cycle();
      dead_cycle_if_crossed(PC, target);
      PC = target;
    }
  }
  // A word branch counts from the operand's second byte.
  void branch_word(bool taken) {
    const std::uint16_t offset = fetch_word();
    if (taken) {
      PC = static_cast<std::uint16_t>(PC - 1 + offset);
    }
  }
  // The condition of the "x0" branches, by the opcode's top three bits: BPL, BMI, BVC, BVS, BCC, BCS, BNE, BEQ.
  [[nodiscard]] bool condition(int number) const {
    constexpr std::array<std::uint8_t, 4> kFlags{kNegative, kOverflow, kCarry, kZero};
    return ((P & kFlags[static_cast<std::size_t>(number >> 1)]) != 0) == ((number & 1) != 0);
  }
  // The operand's first byte, then the return address pushed, then its second: as the chip orders them.
  std::uint16_t call_operand() {
    const std::uint8_t low = fetch();
    dead_cycle();
    push(static_cast<std::uint8_t>(PC >> 8));
    push(static_cast<std::uint8_t>(PC));
    return static_cast<std::uint16_t>(low | fetch() << 8);
  }
  void return_from_subroutine(std::uint8_t discarded) {
    const std::uint8_t low = pull();
    PC = static_cast<std::uint16_t>(low | pull() << 8);
    dead_cycle();
    dead_cycle();
    idle();
    ++PC;
    drop(discarded);
  }
  void enter_interrupt(std::uint16_t vector, bool software);
  void load_map();
  void execute(std::uint8_t opcode);

  // ---- Q and the flat addresses ----
  // Where an operand of four bytes is: in the processor's 64K, or anywhere.
  struct Place {
    std::uint32_t address = 0;
    bool far = false;
  };
  void set_q(std::uint32_t value) {
    A = static_cast<std::uint8_t>(value);
    X = static_cast<std::uint8_t>(value >> 8);
    Y = static_cast<std::uint8_t>(value >> 16);
    Z = static_cast<std::uint8_t>(value >> 24);
  }
  void set_nz_q(std::uint32_t value) {
    set_flag(kZero, value == 0);
    set_flag(kNegative, (value & 0x8000'0000u) != 0);
  }
  std::uint8_t read_at(Place place, unsigned offset) {
    return place.far ? read_far(place.address + offset) : read(static_cast<std::uint16_t>(place.address + offset));
  }
  void write_at(Place place, unsigned offset, std::uint8_t value) {
    if (place.far) {
      write_far(place.address + offset, value);
    } else {
      write(static_cast<std::uint16_t>(place.address + offset), value);
    }
  }
  std::uint32_t read_q(Place place) {
    std::uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i) {
      value |= static_cast<std::uint32_t>(read_at(place, i)) << (8 * i);
    }
    return value;
  }
  void write_q(Place place, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
      write_at(place, i, static_cast<std::uint8_t>(value >> (8 * i)));
    }
  }
  // The four bytes at a base page address: a flat pointer.
  std::uint32_t pointer_far(std::uint8_t offset) {
    std::uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i) {
      value |= static_cast<std::uint32_t>(read(base(static_cast<std::uint8_t>(offset + i)))) << (8 * i);
    }
    return value;
  }
  void accumulator_q(int operation, std::uint32_t value);
  [[nodiscard]] std::uint32_t modified_q(int operation, std::uint32_t value);
  bool execute_q(std::uint8_t opcode);
  bool execute_far(std::uint8_t opcode);
  void execute_accumulator_column(std::uint8_t opcode);
  void execute_bit_operation(std::uint8_t opcode);

  static constexpr std::uint32_t kAddressMask = 0x0FFF'FFFF;
  static constexpr std::uint16_t kVicInterrupts = 0xD019;
  static constexpr std::uint8_t kNeg = 0x42, kEom = 0xEA;
  // What came before the opcode: kPrefixNeg is one NEG, which a second one makes a prefix.
  static constexpr std::uint8_t kPrefixNop = 1, kPrefixNegNeg = 2, kPrefixNeg = 4;
  // MAP's X or Z with this value sets a megabyte
  static constexpr std::uint8_t kMapMegabyte = 0x0F;

  Link& link_;
  std::array<std::uint32_t, 2> map_offset_{};   // the lower and the upper 32K's, 20 bits
  std::array<std::uint8_t, 2> map_megabyte_{};  // and the megabyte that each offset is in
  std::uint8_t map_enable_ = 0;                 // a bit for each 8K block
  std::uint8_t prefix_ = 0;
  bool irq_ = false, nmi_ = false;
  bool irq_seen_ = false, nmi_seen_ = false;  // as the last cycle of an instruction found them
  bool inhibited_ = false;
  bool one_cycle_ = false;  // the last instruction took one cycle: no interrupt after it
  bool is_6502_ = false;    // the instruction being run is one of the 6502's
  bool reset_ = true;
};

template <class Link>
void M45gs02<Link>::reset() {
  B = 0;
  Z = 0;
  SP = static_cast<std::uint16_t>(0x0100 | (SP & 0xFF));
  P = static_cast<std::uint8_t>((P | kExtendDisable | kInterrupt | kBreak) & ~kDecimal);
  map_enable_ = 0;
  map_offset_ = {};
  map_megabyte_ = {};
  prefix_ = 0;
  inhibited_ = false;
  one_cycle_ = false;
  is_6502_ = false;
  nmi_ = false;
  nmi_seen_ = false;
  reset_ = true;
  link_.cpu_map_changed();
}

template <class Link>
void M45gs02<Link>::add(std::uint8_t value) {
  const unsigned carry = (P & kCarry) != 0 ? 1 : 0;
  if ((P & kDecimal) == 0) {
    const unsigned sum = A + value + carry;
    set_flag(kOverflow, (~(A ^ value) & (A ^ sum) & 0x80) != 0);
    set_flag(kCarry, sum > 0xFF);
    A = static_cast<std::uint8_t>(sum);
  } else {
    unsigned low = (A & 0x0Fu) + (value & 0x0Fu) + carry;
    if (low > 9) {
      low = ((low + 6) & 0x0F) + 0x10;
    }
    unsigned sum = (A & 0xF0u) + (value & 0xF0u) + low;
    set_flag(kOverflow, (~(A ^ value) & (A ^ sum) & 0x80) != 0);
    if (sum > 0x9F) {
      sum += 0x60;
    }
    set_flag(kCarry, sum > 0xFF);
    A = static_cast<std::uint8_t>(sum);
  }
  set_nz(A);
}

template <class Link>
void M45gs02<Link>::subtract(std::uint8_t value) {
  const int borrow = (P & kCarry) != 0 ? 0 : 1;
  int difference = A - value - borrow;
  const int low = (A & 0x0F) - (value & 0x0F) - borrow;
  set_flag(kOverflow, ((A ^ value) & (A ^ difference) & 0x80) != 0);
  set_flag(kCarry, difference >= 0);
  if ((P & kDecimal) != 0) {
    if (difference < 0) {
      difference -= 0x60;
    }
    if (low < 0) {
      difference -= 0x06;
    }
  }
  A = static_cast<std::uint8_t>(difference);
  set_nz(A);
}

template <class Link>
void M45gs02<Link>::enter_interrupt(std::uint16_t vector, bool software) {
  push(static_cast<std::uint8_t>(PC >> 8));
  push(static_cast<std::uint8_t>(PC));
  push(static_cast<std::uint8_t>(software ? P | kBreak : P & ~kBreak));
  P = static_cast<std::uint8_t>((P | kInterrupt) & ~kDecimal);
  PC = read_word(vector);
}

template <class Link>
void M45gs02<Link>::load_map() {
  if (X == kMapMegabyte) {
    map_megabyte_[0] = A;
  } else {
    map_offset_[0] = static_cast<std::uint32_t>(A << 8 | (X & 0x0F) << 16);
    map_enable_ = static_cast<std::uint8_t>((map_enable_ & 0xF0) | X >> 4);
  }
  if (Z == kMapMegabyte) {
    map_megabyte_[1] = Y;
  } else {
    map_offset_[1] = static_cast<std::uint32_t>(Y << 8 | (Z & 0x0F) << 16);
    map_enable_ = static_cast<std::uint8_t>((map_enable_ & 0x0F) | (Z & 0xF0));
  }
  inhibited_ = true;
  link_.cpu_map_changed();
}

template <class Link>
void M45gs02<Link>::step() {
  constexpr std::uint16_t kNmiVector = 0xFFFA, kResetVector = 0xFFFC, kIrqVector = 0xFFFE;
  if (reset_) {
    reset_ = false;
    constexpr int kResetDeadCycles = 4;
    for (int i = 0; i < kResetDeadCycles; ++i) {
      idle();
    }
    PC = read_word(kResetVector);
    return;
  }
  bool interrupted = false;
  if (!inhibited_ && !one_cycle_ && prefix_ == 0) {
    const bool nmi = nmi_seen_;
    if (nmi || (irq_seen_ && (P & kInterrupt) == 0)) {
      if (nmi) {
        nmi_ = false;
      }
      is_6502_ = false;
      idle();
      idle();
      enter_interrupt(nmi ? kNmiVector : kIrqVector, false);
      interrupted = true;
    }
  }
  link_.cpu_instruction(PC, interrupted);
  one_cycle_ = false;
  sample_interrupts();
  const std::uint8_t opcode = link_.cpu_fetch(PC++, true);
  const std::uint8_t prefix = prefix_;
  if (prefix != 0 && prefix != kPrefixNeg) {
    const bool quad = (prefix & kPrefixNegNeg) != 0;
    if ((quad && execute_q(opcode)) || ((prefix & kPrefixNop) != 0 && execute_far(opcode))) {
      prefix_ = 0;
      return;
    }
  }
  execute(opcode);
  // the prefixes have run as the instructions they are: now they count for what follows
  if (opcode == kNeg) {
    prefix_ = prefix == kPrefixNeg ? kPrefixNegNeg : kPrefixNeg;
  } else if (opcode == kEom) {
    prefix_ = static_cast<std::uint8_t>((prefix == kPrefixNegNeg ? kPrefixNegNeg : 0) | kPrefixNop);
  } else {
    prefix_ = 0;
  }
}

// ORQ, ANDQ, EORQ, ADCQ, LDQ, CPQ and SBCQ, by the opcode's top three bits. There is no decimal mode for Q.
template <class Link>
void M45gs02<Link>::accumulator_q(int operation, std::uint32_t value) {
  const std::uint32_t before = q();
  std::uint32_t result = before;
  switch (operation) {
  case 0: result = before | value; break;
  case 1: result = before & value; break;
  case 2: result = before ^ value; break;
  case 3: {
    const std::uint64_t sum = static_cast<std::uint64_t>(before) + value + ((P & kCarry) != 0 ? 1u : 0u);
    result = static_cast<std::uint32_t>(sum);
    set_flag(kCarry, (sum >> 32) != 0);
    set_flag(kOverflow, (~(before ^ value) & (before ^ result) & 0x8000'0000u) != 0);
    break;
  }
  case 5: result = value; break;
  case 6:
    set_flag(kCarry, before >= value);
    set_nz_q(before - value);
    return;
  default: {
    const std::uint64_t difference =
        static_cast<std::uint64_t>(before) - value - ((P & kCarry) != 0 ? 0u : 1u);
    result = static_cast<std::uint32_t>(difference);
    set_flag(kCarry, (difference >> 32) == 0);
    set_flag(kOverflow, ((before ^ value) & (before ^ result) & 0x8000'0000u) != 0);
    break;
  }
  }
  set_q(result);
  set_nz_q(result);
}

// ASLQ, ROLQ, LSRQ, RORQ, DEQ and INQ, by the opcode's top three bits, and ASRQ as 8.
template <class Link>
std::uint32_t M45gs02<Link>::modified_q(int operation, std::uint32_t value) {
  constexpr std::uint32_t kTop = 0x8000'0000u;
  const bool carry = (P & kCarry) != 0;
  std::uint32_t result = value;
  switch (operation) {
  case 0:
    set_flag(kCarry, (value & kTop) != 0);
    result = value << 1;
    break;
  case 1:
    set_flag(kCarry, (value & kTop) != 0);
    result = value << 1 | (carry ? 1u : 0u);
    break;
  case 2:
    set_flag(kCarry, (value & 1) != 0);
    result = value >> 1;
    break;
  case 3:
    set_flag(kCarry, (value & 1) != 0);
    result = value >> 1 | (carry ? kTop : 0u);
    break;
  case 6: result = value - 1; break;
  case 8:
    set_flag(kCarry, (value & 1) != 0);
    result = value >> 1 | (value & kTop);
    break;
  default: result = value + 1; break;
  }
  set_nz_q(result);
  return result;
}

// An instruction after NEG NEG, with NOP after those or not. False when the opcode has no Q form: it then runs as
// it is.
template <class Link>
bool M45gs02<Link>::execute_q(std::uint8_t opcode) {
  constexpr int kStore = 4, kLoad = 5, kAsr = 8;
  const bool flat = (prefix_ & kPrefixNop) != 0;
  const int operation = opcode >> 5;
  is_6502_ = false;
  if ((opcode & 0x1F) == 0x12) {  // (bp) or [bp]: Z is added by LDQ alone
    const std::uint8_t offset = fetch();
    const std::uint32_t index = operation == kLoad ? std::uint32_t{Z} : 0u;
    const Place place = flat ? Place{pointer_far(offset) + index, true}
                             : Place{static_cast<std::uint16_t>(pointer(offset) + index), false};
    if (operation == kStore) {
      write_q(place, q());
    } else {
      accumulator_q(operation, read_q(place));
    }
    return true;
  }
  if (flat) {
    return false;
  }
  switch (opcode) {
  case 0x05: case 0x25: case 0x45: case 0x65: case 0xA5: case 0xC5: case 0xE5:
    accumulator_q(operation, read_q({base_page(), false}));
    return true;
  case 0x0D: case 0x2D: case 0x4D: case 0x6D: case 0xAD: case 0xCD: case 0xED:
    accumulator_q(operation, read_q({absolute(), false}));
    return true;
  case 0x85: write_q({base_page(), false}, q()); return true;  // STQ
  case 0x8D: write_q({absolute(), false}, q()); return true;
  case 0x24: case 0x2C: {  // BITQ
    const std::uint32_t value = read_q({opcode == 0x24 ? base_page() : absolute(), false});
    set_flag(kZero, (q() & value) == 0);
    set_flag(kNegative, (value & 0x8000'0000u) != 0);
    set_flag(kOverflow, (value & 0x4000'0000u) != 0);
    return true;
  }
  case 0x0A: case 0x2A: case 0x4A: case 0x6A: case 0x1A: case 0x3A:  // on Q itself
    idle();
    set_q(modified_q(opcode == 0x1A ? 7 : opcode == 0x3A ? 6 : operation, q()));
    return true;
  case 0x43:  // ASRQ
    idle();
    set_q(modified_q(kAsr, q()));
    return true;
  case kNeg: {  // NEGQ
    idle();
    const std::uint32_t result = 0u - q();
    set_q(result);
    set_nz_q(result);
    return true;
  }
  default: break;
  }
  // the read-modify-write ones in memory
  int change = operation;
  Place place;
  switch (opcode) {
  case 0x06: case 0x26: case 0x46: case 0x66: case 0xC6: case 0xE6: place = {base_page(), false}; break;
  case 0x16: case 0x36: case 0x56: case 0x76: case 0xD6: case 0xF6: place = {base_page_indexed(X), false}; break;
  case 0x0E: case 0x2E: case 0x4E: case 0x6E: case 0xCE: case 0xEE: place = {absolute(), false}; break;
  case 0x1E: case 0x3E: case 0x5E: case 0x7E: case 0xDE: case 0xFE:
    place = {absolute_indexed(X, Access::Modify), false};
    break;
  case 0x44: place = {base_page(), false}; change = kAsr; break;
  case 0x54: place = {base_page_indexed(X), false}; change = kAsr; break;
  default: return false;
  }
  write_q(place, modified_q(change, read_q(place)));
  return true;
}

// An instruction after NOP alone: the eight of A with (bp),Z take a flat pointer. False for any other.
template <class Link>
bool M45gs02<Link>::execute_far(std::uint8_t opcode) {
  if ((opcode & 0x1F) != 0x12) {
    return false;
  }
  is_6502_ = false;
  const int operation = opcode >> 5;
  const std::uint32_t address = pointer_far(fetch()) + Z;
  if (operation == 4) {
    write_far(address, A);
  } else {
    accumulator(operation, read_far(address));
  }
  return true;
}

// Column 1 and its companions: ORA, AND, EOR, ADC, STA, LDA, CMP and SBC, eight addressing modes each.
template <class Link>
void M45gs02<Link>::execute_accumulator_column(std::uint8_t opcode) {
  const int operation = opcode >> 5;
  const bool store = operation == 4;
  const Access access = store ? Access::Write : Access::Read;
  std::uint16_t address = 0;
  switch (opcode & 0x1F) {
  case 0x01: address = indirect_x(); break;
  case 0x05: address = base_page(); break;
  case 0x09:  // immediate (BIT # in STA's place is not one of these)
    accumulator(operation, fetch());
    return;
  case 0x0D: address = absolute(); break;
  case 0x11: address = indirect_y(access); break;
  case 0x12: address = indirect_z(); break;
  case 0x15: address = base_page_indexed(X); break;
  case 0x19: address = absolute_indexed(Y, access); break;
  default: address = absolute_indexed(X, access); break;  // 0x1D
  }
  if (store) {
    write(address, A);
  } else {
    accumulator(operation, read(address));
  }
}

// Columns 7 and F: RMB, SMB, BBR and BBS.
template <class Link>
void M45gs02<Link>::execute_bit_operation(std::uint8_t opcode) {
  const auto bit = static_cast<std::uint8_t>(1 << ((opcode >> 4) & 7));
  const bool set = (opcode & 0x80) != 0;
  const std::uint16_t address = base_page();
  const std::uint8_t value = read(address);
  if ((opcode & 0x08) == 0) {
    write(address, static_cast<std::uint8_t>(set ? value | bit : value & ~bit));
    return;
  }
  const auto offset = static_cast<std::int8_t>(fetch());
  if (((value & bit) != 0) == set) {
    PC = static_cast<std::uint16_t>(PC + offset);
  }
}

template <class Link>
void M45gs02<Link>::execute(std::uint8_t opcode) {
  is_6502_ = (k6502Opcodes[opcode >> 4] & (1 << (opcode & 0x0F))) != 0;
  // an instruction of one cycle, with the 6502's second one at the C64's speed
  const auto quick = [this] {
    one_cycle_ = true;
    dead_cycle();
  };
  switch (opcode) {
  case 0x00:  // BRK
    static_cast<void>(fetch());
    enter_interrupt(0xFFFE, true);
    break;
  case 0x02: idle(); set_flag(kExtendDisable, false); break;  // CLE
  case 0x03: idle(); set_flag(kExtendDisable, true); break;   // SEE
  case 0x04: test_and_change(base_page(), true); break;       // TSB
  case 0x0C: test_and_change(absolute(), true); break;
  case 0x14: test_and_change(base_page(), false); break;  // TRB
  case 0x1C: test_and_change(absolute(), false); break;

  // the shifts, INC and DEC
  case 0x06: case 0x26: case 0x46: case 0x66: case 0xC6: case 0xE6: modify(opcode >> 5, base_page()); break;
  case 0x16: case 0x36: case 0x56: case 0x76: case 0xD6: case 0xF6: modify(opcode >> 5, base_page_indexed(X)); break;
  case 0x0E: case 0x2E: case 0x4E: case 0x6E: case 0xCE: case 0xEE: modify(opcode >> 5, absolute()); break;
  case 0x1E: case 0x3E: case 0x5E: case 0x7E: case 0xDE: case 0xFE:
    modify(opcode >> 5, absolute_indexed(X, Access::Modify));
    break;
  case 0x0A: case 0x2A: case 0x4A: case 0x6A: A = modified(opcode >> 5, A); quick(); break;
  case 0x1A: load(A, static_cast<std::uint8_t>(A + 1)); quick(); break;  // INC A
  case 0x3A: load(A, static_cast<std::uint8_t>(A - 1)); quick(); break;  // DEC A
  case 0x42:  // NEG
    idle();
    load(A, static_cast<std::uint8_t>(-A));
    break;
  case 0x43: idle(); A = shifted_right_signed(A); break;  // ASR
  case 0x44: shift_right_signed_at(base_page()); break;
  case 0x54: shift_right_signed_at(base_page_indexed(X)); break;
  case 0xCB: shift_word(absolute(), false); break;  // ASW
  case 0xEB: shift_word(absolute(), true); break;   // ROW
  case 0xC3: step_word(fetch(), -1); break;         // DEW
  case 0xE3: step_word(fetch(), 1); break;          // INW

  // branches
  case 0x10: case 0x30: case 0x50: case 0x70: case 0x90: case 0xB0: case 0xD0: case 0xF0:
    branch(condition(opcode >> 5));
    break;
  case 0x13: case 0x33: case 0x53: case 0x73: case 0x93: case 0xB3: case 0xD3: case 0xF3:
    branch_word(condition(opcode >> 5));
    break;
  case 0x80: branch(true); break;       // BRA
  case 0x83: branch_word(true); break;  // BRA, a word away
  case 0x63: {                          // BSR
    const std::uint16_t offset = call_operand();
    PC = static_cast<std::uint16_t>(PC - 1 + offset);
    break;
  }

  // jumps, calls and returns
  case 0x20: PC = call_operand(); break;             // JSR
  case 0x22: PC = read_word(call_operand()); break;  // JSR ()
  case 0x23: PC = read_word(static_cast<std::uint16_t>(call_operand() + X)); break;
  case 0x4C: PC = absolute(); break;  // JMP
  case 0x6C: PC = read_word(absolute()); break;
  case 0x7C: PC = read_word(static_cast<std::uint16_t>(absolute() + X)); break;
  case 0x40: {  // RTI
    dead_cycle();
    pull_status();
    const std::uint8_t low = pull();
    PC = static_cast<std::uint16_t>(low | pull() << 8);
    idle();
    break;
  }
  case 0x60: return_from_subroutine(0); break;  // RTS
  case 0x62: {                                  // RTN
    const std::uint8_t discarded = fetch();
    idle();
    idle();
    return_from_subroutine(discarded);
    break;
  }

  // the stack
  case 0x08: push_register(static_cast<std::uint8_t>(P | kBreak)); break;  // PHP
  case 0x48: push_register(A); break;
  case 0x5A: push_register(Y); break;
  case 0xDA: push_register(X); break;
  case 0xDB: push_register(Z); break;
  case 0x28:  // PLP
    idle();
    dead_cycle();
    pull_status();
    break;
  case 0x68: load(A, pull_register()); break;
  case 0x7A: load(Y, pull_register()); break;
  case 0xFA: load(X, pull_register()); break;
  case 0xFB: load(Z, pull_register()); break;
  case 0xF4: push_word(fetch_word()); break;  // PHW
  case 0xFC: push_word(read_word(absolute())); break;

  // flags
  case 0x18: set_flag(kCarry, false); quick(); break;
  case 0x38: set_flag(kCarry, true); quick(); break;
  case 0x58: idle(); set_flag(kInterrupt, false); break;  // CLI: two cycles, so an interrupt may follow it
  case 0x78: set_flag(kInterrupt, true); quick(); break;
  case 0xB8: set_flag(kOverflow, false); quick(); break;
  case 0xD8: set_flag(kDecimal, false); quick(); break;
  case 0xF8: set_flag(kDecimal, true); quick(); break;

  // transfers
  case 0x0B: load(Y, static_cast<std::uint8_t>(SP >> 8)); quick(); break;  // TSY
  case 0x2B: SP = static_cast<std::uint16_t>(Y << 8 | (SP & 0xFF)); quick(); break;  // TYS
  case 0x4B: load(Z, A); quick(); break;                                             // TAZ
  case 0x5B: B = A; quick(); break;                                                  // TAB
  case 0x6B: load(A, Z); quick(); break;                                             // TZA
  case 0x7B: load(A, B); quick(); break;                                             // TBA
  case 0x8A: load(A, X); quick(); break;
  case 0x98: load(A, Y); quick(); break;
  case 0x9A: SP = static_cast<std::uint16_t>((SP & 0xFF00) | X); quick(); break;  // TXS
  case 0xA8: load(Y, A); quick(); break;
  case 0xAA: load(X, A); quick(); break;
  case 0xBA: load(X, static_cast<std::uint8_t>(SP)); quick(); break;  // TSX
  case 0x1B: load(Z, static_cast<std::uint8_t>(Z + 1)); quick(); break;
  case 0x3B: load(Z, static_cast<std::uint8_t>(Z - 1)); quick(); break;
  case 0x88: load(Y, static_cast<std::uint8_t>(Y - 1)); quick(); break;
  case 0xC8: load(Y, static_cast<std::uint8_t>(Y + 1)); quick(); break;
  case 0xCA: load(X, static_cast<std::uint8_t>(X - 1)); quick(); break;
  case 0xE8: load(X, static_cast<std::uint8_t>(X + 1)); quick(); break;

  // the mapper
  case 0x5C: load_map(); one_cycle_ = true; break;  // MAP
  case 0xEA:                                        // EOM, the 6502's NOP
    inhibited_ = false;
    quick();
    break;

  // BIT
  case 0x24: test_bits(read(base_page())); break;
  case 0x2C: test_bits(read(absolute())); break;
  case 0x34: test_bits(read(base_page_indexed(X))); break;
  case 0x3C: test_bits(read(absolute_indexed(X, Access::Read))); break;
  case 0x89: test_bits(fetch()); break;

  // loads
  case 0xA0: load(Y, fetch()); break;
  case 0xA2: load(X, fetch()); break;
  case 0xA3: load(Z, fetch()); break;
  case 0xA4: load(Y, read(base_page())); break;
  case 0xA6: load(X, read(base_page())); break;
  case 0xAB: load(Z, read(absolute())); break;
  case 0xAC: load(Y, read(absolute())); break;
  case 0xAE: load(X, read(absolute())); break;
  case 0xB4: load(Y, read(base_page_indexed(X))); break;
  case 0xB6: load(X, read(base_page_indexed(Y))); break;
  case 0xBB: load(Z, read(absolute_indexed(X, Access::Read))); break;
  case 0xBC: load(Y, read(absolute_indexed(X, Access::Read))); break;
  case 0xBE: load(X, read(absolute_indexed(Y, Access::Read))); break;
  case 0xE2: load(A, read(stack_indirect_y())); break;

  // stores
  case 0x64: write(base_page(), Z); break;
  case 0x74: write(base_page_indexed(X), Z); break;
  case 0x9C: write(absolute(), Z); break;
  case 0x9E: write(absolute_indexed(X, Access::Write), Z); break;
  case 0x84: write(base_page(), Y); break;
  case 0x8C: write(absolute(), Y); break;
  case 0x94: write(base_page_indexed(X), Y); break;
  case 0x8B: write(absolute_indexed(X, Access::Write), Y); break;
  case 0x86: write(base_page(), X); break;
  case 0x8E: write(absolute(), X); break;
  case 0x96: write(base_page_indexed(Y), X); break;
  case 0x9B: write(absolute_indexed(Y, Access::Write), X); break;
  case 0x82: write(stack_indirect_y(), A); break;

  // compares
  case 0xC0: compare(Y, fetch()); break;
  case 0xC4: compare(Y, read(base_page())); break;
  case 0xCC: compare(Y, read(absolute())); break;
  case 0xE0: compare(X, fetch()); break;
  case 0xE4: compare(X, read(base_page())); break;
  case 0xEC: compare(X, read(absolute())); break;
  case 0xC2: compare(Z, fetch()); break;
  case 0xD4: compare(Z, read(base_page())); break;
  case 0xDC: compare(Z, read(absolute())); break;

  default:
    if ((opcode & 0x07) == 0x07) {
      execute_bit_operation(opcode);
    } else {
      execute_accumulator_column(opcode);
    }
    break;
  }
}

template <class Link>
void M45gs02<Link>::sync_state(emu::StateArchive& ar) {
  ar.section("M45gs02", 1, [&] {
    ar.sync_array("map_megabyte", std::span(map_megabyte_));
    ar.sync("prefix", prefix_);
    ar.sync("A", A);
    ar.sync("X", X);
    ar.sync("Y", Y);
    ar.sync("Z", Z);
    ar.sync("B", B);
    ar.sync("P", P);
    ar.sync("SP", SP);
    ar.sync("PC", PC);
    ar.sync_array("map_offset", std::span(map_offset_));
    ar.sync("map_enable", map_enable_);
    ar.sync("irq", irq_);
    ar.sync("nmi", nmi_);
    ar.sync("irq_seen", irq_seen_);
    ar.sync("nmi_seen", nmi_seen_);
    ar.sync("inhibited", inhibited_);
    ar.sync("one_cycle", one_cycle_);
    ar.sync("reset", reset_);
  });
  if (ar.is_reading()) {
    link_.cpu_map_changed();
  }
}

} // namespace vitrine::devices
