// SPDX-License-Identifier: MIT AND BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) 2018 Nicolas Allemand
// Derived from: github.com/superzazu/8080 @ 274ffd700b (i8080.c: the instructions both processors have), and MAME
//   src/devices/cpu/i8085/i8085.cpp, copyright-holders Juergen Buchmueller, Roberto Fresca, Grull Osgo (the 8085's
//   T-states, interrupts and undocumented instructions)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.

#pragma once

#include "devices/cpu/i8080/i8080.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

namespace i8085_detail {

// T-states of each opcode, a condition that fails and all: see kJumpTaken and the others for one that holds.
inline constexpr std::array<std::uint8_t, 256> kOpcodeCycles = {
    // 0  1   2   3   4   5   6   7   8   9   A   B   C   D   E   F
    4, 10, 7,  6,  4,  4,  7,  4,  10, 10, 7,  6,  4, 4,  7, 4,  // 0
    7, 10, 7,  6,  4,  4,  7,  4,  10, 10, 7,  6,  4, 4,  7, 4,  // 1
    4, 10, 16, 6,  4,  4,  7,  4,  10, 10, 16, 6,  4, 4,  7, 4,  // 2
    4, 10, 13, 6,  10, 10, 10, 4,  10, 10, 13, 6,  4, 4,  7, 4,  // 3
    4, 4,  4,  4,  4,  4,  7,  4,  4,  4,  4,  4,  4, 4,  7, 4,  // 4
    4, 4,  4,  4,  4,  4,  7,  4,  4,  4,  4,  4,  4, 4,  7, 4,  // 5
    4, 4,  4,  4,  4,  4,  7,  4,  4,  4,  4,  4,  4, 4,  7, 4,  // 6
    7, 7,  7,  7,  7,  7,  5,  7,  4,  4,  4,  4,  4, 4,  7, 4,  // 7
    4, 4,  4,  4,  4,  4,  7,  4,  4,  4,  4,  4,  4, 4,  7, 4,  // 8
    4, 4,  4,  4,  4,  4,  7,  4,  4,  4,  4,  4,  4, 4,  7, 4,  // 9
    4, 4,  4,  4,  4,  4,  7,  4,  4,  4,  4,  4,  4, 4,  7, 4,  // A
    4, 4,  4,  4,  4,  4,  7,  4,  4,  4,  4,  4,  4, 4,  7, 4,  // B
    6, 10, 7,  7,  9,  12, 7,  12, 6,  10, 7,  6,  9, 9,  7, 12, // C
    6, 10, 7,  10, 9,  12, 7,  12, 6,  10, 7,  10, 9, 7,  7, 12, // D
    6, 10, 7,  16, 9,  12, 7,  12, 6,  6,  7,  4,  9, 10, 7, 12, // E
    6, 10, 7,  4,  9,  12, 7,  12, 6,  6,  7,  4,  9, 7,  7, 12  // F
};
inline constexpr std::uint32_t kJumpTaken = 3;
inline constexpr std::uint32_t kCallTaken = 9;
inline constexpr std::uint32_t kReturnTaken = 6; // and RSTV
inline constexpr std::uint32_t kInterruptCycles = 12;

} // namespace i8085_detail

// The Intel 8085A (the 80C85 is the same to a program), an instruction at a time. It has the 8080's instructions, with
// T-states of its own, and:
//
//   - RIM and SIM: the serial pins, and the masks of three interrupts of its own;
//   - TRAP, which nothing masks; RST 7.5, an edge the chip remembers; RST 6.5 and RST 5.5, levels; and INTR, whose
//     instruction the machine supplies;
//   - ten instructions Intel left out of its manuals: DSUB, ARHL, RDEL, LDHI, LDSI, RSTV, SHLX, LHLX, JNK and JK;
//   - two flags likewise: V, a signed overflow (bit 1), and K (bit 5), the sign the result would have without one,
//     which INX and DCX set instead when they pass 0.
//
// Link is I8080's, and:
//
//   bool serial_in();             // the SID pin
//   void serial_out(bool level);  // the SOD pin
template <class Link>
class I8085 {
public:
  explicit I8085(Link& link) : link_(link) { reset(); }

  std::uint8_t A = 0, B = 0, C = 0, D = 0, E = 0, H = 0, L = 0;
  std::uint16_t SP = 0, PC = 0;
  bool SF = false, ZF = false, KF = false, HF = false, PF = false, VF = false, CF = false;
  bool IFF = false;
  bool Halted = false;
  std::uint64_t cycles = 0;

  // The RESET IN pin: the registers other than these keep what they held.
  void reset_line() {
    PC = 0;
    IFF = false;
    Halted = false;
    masks_ = kAllMasks;
    rst75_pending_ = false;
    trap_pending_ = false;
    before_trap_.known = false;
    delay_ = 0;
    in_interrupt_ = false;
    link_.serial_out(false);
  }
  // Power on.
  void reset() {
    A = B = C = D = E = H = L = 0;
    SP = 0;
    SF = ZF = KF = HF = PF = VF = CF = false;
    cycles = 0;
    trap_ = rst75_ = rst65_ = rst55_ = intr_ = false;
    reset_line();
  }

  // One instruction, one interrupt's acknowledgement, or a short wait while halted. Returns its T-states.
  std::uint32_t step() {
    if (delay_ > 0) {
      --delay_; // the instruction after EI comes first
    } else if (take_interrupt()) {
      return i8085_detail::kInterruptCycles;
    }
    if (Halted) {
      constexpr std::uint32_t kIdle = 4;
      cycles += kIdle;
      return kIdle;
    }
    link_.instruction_start(PC, in_interrupt_);
    in_interrupt_ = false;
    return execute(link_.fetch(PC++));
  }

  // ---- the interrupt pins ----
  void set_trap(bool level) {
    if (level && !trap_) {
      trap_pending_ = true;
    } else if (!level) {
      trap_pending_ = false; // it must stay high until it is taken
    }
    trap_ = level;
  }
  void set_rst75(bool level) {
    if (level && !rst75_) {
      rst75_pending_ = true;
    }
    rst75_ = level;
  }
  void set_rst65(bool level) { rst65_ = level; }
  void set_rst55(bool level) { rst55_ = level; }
  // INTR, and the RST the machine puts on the bus when it is acknowledged.
  void set_interrupt(bool level, std::uint8_t opcode = 0xFF) {
    intr_ = level;
    intr_opcode_ = opcode;
  }

  // INTR where an 8259 supplies a CALL: the machine asks whether the processor would take it now, runs the acknowledge
  // and gives the address. Returns the T-states.
  [[nodiscard]] bool accepts_interrupt() const { return IFF && delay_ == 0; }
  std::uint32_t call_interrupt(std::uint16_t address) {
    constexpr std::uint32_t kCallCycles = 18;
    enter(address);
    cycles += kCallCycles - i8085_detail::kInterruptCycles;
    return kCallCycles;
  }

  // ---- paired registers ----
  [[nodiscard]] std::uint16_t bc() const { return pair(B, C); }
  [[nodiscard]] std::uint16_t de() const { return pair(D, E); }
  [[nodiscard]] std::uint16_t hl() const { return pair(H, L); }
  void set_bc(std::uint16_t value) { split(value, B, C); }
  void set_de(std::uint16_t value) { split(value, D, E); }
  void set_hl(std::uint16_t value) { split(value, H, L); }
  [[nodiscard]] std::uint8_t psw() const {
    return static_cast<std::uint8_t>((SF ? 0x80 : 0) | (ZF ? 0x40 : 0) | (KF ? 0x20 : 0) | (HF ? 0x10 : 0) |
                                     (PF ? 0x04 : 0) | (VF ? 0x02 : 0) | (CF ? 0x01 : 0));
  }
  void set_psw(std::uint8_t value) {
    SF = (value & 0x80) != 0;
    ZF = (value & 0x40) != 0;
    KF = (value & 0x20) != 0;
    HF = (value & 0x10) != 0;
    PF = (value & 0x04) != 0;
    VF = (value & 0x02) != 0;
    CF = (value & 0x01) != 0;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("I8085", 1, [&] {
      std::uint8_t flags = psw();
      archive.sync("a", A);
      archive.sync("b", B);
      archive.sync("c", C);
      archive.sync("d", D);
      archive.sync("e", E);
      archive.sync("h", H);
      archive.sync("l", L);
      archive.sync("flags", flags);
      archive.sync("sp", SP);
      archive.sync("pc", PC);
      archive.sync("iff", IFF);
      archive.sync("halted", Halted);
      archive.sync("cycles", cycles);
      archive.sync("masks", masks_);
      archive.sync("trap", trap_);
      archive.sync("trap_pending", trap_pending_);
      archive.sync("rst75", rst75_);
      archive.sync("rst75_pending", rst75_pending_);
      archive.sync("rst65", rst65_);
      archive.sync("rst55", rst55_);
      archive.sync("intr", intr_);
      archive.sync("intr_opcode", intr_opcode_);
      archive.sync("before_trap_known", before_trap_.known);
      archive.sync("before_trap_enabled", before_trap_.enabled);
      archive.sync("delay", delay_);
      archive.sync("in_interrupt", in_interrupt_);
      if (archive.is_reading()) {
        set_psw(flags);
      }
    });
  }

private:
  static constexpr std::uint8_t kMask55 = 0x01;
  static constexpr std::uint8_t kMask65 = 0x02;
  static constexpr std::uint8_t kMask75 = 0x04;
  static constexpr std::uint8_t kAllMasks = 0x07;

  static std::uint16_t pair(std::uint8_t high, std::uint8_t low) {
    return static_cast<std::uint16_t>((static_cast<unsigned>(high) << 8) | low);
  }
  static void split(std::uint16_t value, std::uint8_t& high, std::uint8_t& low) {
    high = static_cast<std::uint8_t>(value >> 8);
    low = static_cast<std::uint8_t>(value & 0xFF);
  }

  // ---- interrupts ----
  bool take_interrupt() {
    constexpr std::uint16_t kTrap = 0x24;
    constexpr std::uint16_t kRst55 = 0x2C;
    constexpr std::uint16_t kRst65 = 0x34;
    constexpr std::uint16_t kRst75 = 0x3C;
    if (trap_pending_) {
      trap_pending_ = false;
      before_trap_ = {true, IFF};
      enter(kTrap);
    } else if (!IFF) {
      return false;
    } else if (rst75_pending_ && (masks_ & kMask75) == 0) {
      rst75_pending_ = false;
      enter(kRst75);
    } else if (rst65_ && (masks_ & kMask65) == 0) {
      enter(kRst65);
    } else if (rst55_ && (masks_ & kMask55) == 0) {
      enter(kRst55);
    } else if (intr_) {
      enter(static_cast<std::uint16_t>(intr_opcode_ & 0x38));
    } else {
      return false;
    }
    return true;
  }
  void enter(std::uint16_t address) {
    IFF = false;
    Halted = false;
    push(PC);
    PC = address;
    in_interrupt_ = true;
    cycles += i8085_detail::kInterruptCycles;
  }

  [[nodiscard]] std::uint8_t read_interrupt_mask() {
    // The first RIM after a TRAP tells whether interrupts were enabled before it.
    const bool enabled = before_trap_.known ? before_trap_.enabled : IFF;
    before_trap_.known = false;
    return static_cast<std::uint8_t>((link_.serial_in() ? 0x80 : 0) | (rst75_pending_ ? 0x40 : 0) |
                                     (rst65_ ? 0x20 : 0) | (rst55_ ? 0x10 : 0) | (enabled ? 0x08 : 0) | masks_);
  }
  void set_interrupt_mask(std::uint8_t value) {
    if ((value & 0x08) != 0) {
      masks_ = value & kAllMasks;
    }
    if ((value & 0x10) != 0) {
      rst75_pending_ = false;
    }
    if ((value & 0x40) != 0) {
      link_.serial_out((value & 0x80) != 0);
    }
  }

  // ---- flags ----
  void set_zsp(std::uint8_t value) {
    ZF = value == 0;
    SF = (value & 0x80) != 0;
    PF = i8080_detail::kEvenParity[value] != 0;
  }
  void set_overflow(bool overflow) {
    VF = overflow;
    KF = SF != overflow;
  }

  void add(std::uint8_t value, bool carry) {
    const unsigned sum = static_cast<unsigned>(A) + value + (carry ? 1u : 0u);
    const auto result = static_cast<std::uint8_t>(sum & 0xFF);
    CF = sum > 0xFF;
    HF = ((A ^ value ^ result) & 0x10) != 0;
    set_zsp(result);
    set_overflow((~(A ^ value) & (A ^ result) & 0x80) != 0);
    A = result;
  }
  [[nodiscard]] std::uint8_t subtract(std::uint8_t value, bool borrow) {
    const unsigned difference = static_cast<unsigned>(A) - value - (borrow ? 1u : 0u);
    const auto result = static_cast<std::uint8_t>(difference & 0xFF);
    CF = (difference & 0x100) != 0;
    HF = ((A ^ value ^ result) & 0x10) == 0;
    set_zsp(result);
    set_overflow(((A ^ value) & (A ^ result) & 0x80) != 0);
    return result;
  }
  void logic(std::uint8_t result, bool half_carry) {
    A = result;
    CF = false;
    HF = half_carry;
    set_zsp(result);
    set_overflow(false);
  }
  [[nodiscard]] std::uint8_t increment(std::uint8_t value) {
    const auto result = static_cast<std::uint8_t>(value + 1);
    HF = (result & 0x0F) == 0;
    set_zsp(result);
    set_overflow(result == 0x80);
    return result;
  }
  [[nodiscard]] std::uint8_t decrement(std::uint8_t value) {
    const auto result = static_cast<std::uint8_t>(value - 1);
    HF = (result & 0x0F) != 0x0F;
    set_zsp(result);
    set_overflow(result == 0x7F);
    return result;
  }
  void decimal_adjust() {
    const bool low = HF || (A & 0x0F) > 9;
    const bool high = CF || A > 0x99;
    add(static_cast<std::uint8_t>((low ? 0x06 : 0) + (high ? 0x60 : 0)), false);
    CF = high;
  }
  void double_add(std::uint16_t value) {
    const std::uint32_t before = hl();
    const std::uint32_t sum = before + value;
    CF = (sum >> 16) != 0;
    VF = (~(before ^ value) & (before ^ sum) & 0x8000) != 0;
    set_hl(static_cast<std::uint16_t>(sum & 0xFFFF));
  }
  // DSUB: HL - BC, whose flags are those of the high bytes' subtraction, save that Z is of all sixteen bits.
  void double_subtract() {
    const std::uint32_t before = hl();
    const std::uint32_t value = bc();
    const std::uint32_t difference = before - value;
    const auto result = static_cast<std::uint16_t>(difference & 0xFFFF);
    set_hl(result);
    set_zsp(H);
    ZF = result == 0;
    CF = before < value;
    HF = ((before ^ value ^ difference) & 0x1000) == 0;
    set_overflow(((before ^ value) & (before ^ difference) & 0x8000) != 0);
  }

  void alu(int operation, std::uint8_t value) {
    switch (operation & 7) {
    case 0: add(value, false); break;
    case 1: add(value, CF); break;
    case 2: A = subtract(value, false); break;
    case 3: A = subtract(value, CF); break;
    case 4: logic(A & value, true); break;
    case 5: logic(A ^ value, false); break;
    case 6: logic(A | value, false); break;
    default: static_cast<void>(subtract(value, false)); break;
    }
  }

  // ---- memory ----
  std::uint8_t next_byte() { return link_.read(PC++); }
  std::uint16_t next_word() {
    const std::uint8_t low = next_byte();
    return pair(next_byte(), low);
  }
  std::uint16_t read_word(std::uint16_t address) {
    const std::uint8_t low = link_.read(address);
    return pair(link_.read(static_cast<std::uint16_t>(address + 1)), low);
  }
  void write_word(std::uint16_t address, std::uint16_t value) {
    link_.write(address, static_cast<std::uint8_t>(value & 0xFF));
    link_.write(static_cast<std::uint16_t>(address + 1), static_cast<std::uint8_t>(value >> 8));
  }
  void push(std::uint16_t value) {
    link_.write(--SP, static_cast<std::uint8_t>(value >> 8));
    link_.write(--SP, static_cast<std::uint8_t>(value & 0xFF));
  }
  std::uint16_t pop() {
    const std::uint16_t value = read_word(SP);
    SP = static_cast<std::uint16_t>(SP + 2);
    return value;
  }

  // ---- operands ----
  std::uint8_t get(int index) {
    switch (index & 7) {
    case 0: return B;
    case 1: return C;
    case 2: return D;
    case 3: return E;
    case 4: return H;
    case 5: return L;
    case 6: return link_.read(hl());
    default: return A;
    }
  }
  void put(int index, std::uint8_t value) {
    switch (index & 7) {
    case 0: B = value; break;
    case 1: C = value; break;
    case 2: D = value; break;
    case 3: E = value; break;
    case 4: H = value; break;
    case 5: L = value; break;
    case 6: link_.write(hl(), value); break;
    default: A = value; break;
    }
  }
  [[nodiscard]] std::uint16_t get_pair(int index) const {
    switch (index & 3) {
    case 0: return bc();
    case 1: return de();
    case 2: return hl();
    default: return SP;
    }
  }
  void put_pair(int index, std::uint16_t value) {
    switch (index & 3) {
    case 0: set_bc(value); break;
    case 1: set_de(value); break;
    case 2: set_hl(value); break;
    default: SP = value; break;
    }
  }
  [[nodiscard]] bool condition(int code) const {
    switch (code & 7) {
    case 0: return !ZF;
    case 1: return ZF;
    case 2: return !CF;
    case 3: return CF;
    case 4: return !PF;
    case 5: return PF;
    case 6: return !SF;
    default: return SF;
    }
  }
  // A jump that isn't taken leaves its address's second byte unread, which is where its three T-states go.
  std::uint32_t jump_if(bool taken) {
    if (!taken) {
      PC = static_cast<std::uint16_t>(PC + 2);
      return 0;
    }
    PC = next_word();
    return i8085_detail::kJumpTaken;
  }
  std::uint32_t call_if(bool taken) {
    if (!taken) {
      PC = static_cast<std::uint16_t>(PC + 2);
      return 0;
    }
    const std::uint16_t address = next_word();
    push(PC);
    PC = address;
    return i8085_detail::kCallTaken;
  }

  std::uint32_t execute(std::uint8_t opcode) {
    std::uint32_t spent = i8085_detail::kOpcodeCycles[opcode];
    const int destination = (opcode >> 3) & 7;
    const int pair_index = (opcode >> 4) & 3;
    if ((opcode & 0xC0) == 0x40) {
      if (opcode == 0x76) {
        Halted = true;
      } else {
        put(destination, get(opcode & 7));
      }
    } else if ((opcode & 0xC0) == 0x80) {
      alu(destination, get(opcode & 7));
    } else if ((opcode & 0xC0) == 0x00) {
      execute_low(opcode, destination, pair_index);
    } else {
      spent += execute_high(opcode, destination, pair_index);
    }
    cycles += spent;
    return spent;
  }

  // Opcodes 00 to 3F.
  void execute_low(std::uint8_t opcode, int destination, int pair_index) {
    switch (opcode & 0x0F) {
    case 0x01: put_pair(pair_index, next_word()); return;             // LXI
    case 0x03: {                                                      // INX
      const auto value = static_cast<std::uint16_t>(get_pair(pair_index) + 1);
      put_pair(pair_index, value);
      KF = value == 0;
      return;
    }
    case 0x09: double_add(get_pair(pair_index)); return;              // DAD
    case 0x0B: {                                                      // DCX
      const auto value = static_cast<std::uint16_t>(get_pair(pair_index) - 1);
      put_pair(pair_index, value);
      KF = value == 0xFFFF;
      return;
    }
    case 0x04:
    case 0x0C: put(destination, increment(get(destination))); return; // INR
    case 0x05:
    case 0x0D: put(destination, decrement(get(destination))); return; // DCR
    case 0x06:
    case 0x0E: put(destination, next_byte()); return;                 // MVI
    default: break;
    }
    switch (opcode) {
    case 0x02: link_.write(bc(), A); break;           // STAX B
    case 0x12: link_.write(de(), A); break;           // STAX D
    case 0x0A: A = link_.read(bc()); break;           // LDAX B
    case 0x1A: A = link_.read(de()); break;           // LDAX D
    case 0x22: write_word(next_word(), hl()); break;  // SHLD
    case 0x2A: set_hl(read_word(next_word())); break; // LHLD
    case 0x32: link_.write(next_word(), A); break;    // STA
    case 0x3A: A = link_.read(next_word()); break;    // LDA
    case 0x07:                                        // RLC
      CF = (A & 0x80) != 0;
      A = static_cast<std::uint8_t>((A << 1) | (CF ? 1 : 0));
      break;
    case 0x0F: // RRC
      CF = (A & 0x01) != 0;
      A = static_cast<std::uint8_t>((A >> 1) | (CF ? 0x80 : 0));
      break;
    case 0x17: { // RAL
      const bool carry = CF;
      CF = (A & 0x80) != 0;
      A = static_cast<std::uint8_t>((A << 1) | (carry ? 1 : 0));
      break;
    }
    case 0x1F: { // RAR
      const bool carry = CF;
      CF = (A & 0x01) != 0;
      A = static_cast<std::uint8_t>((A >> 1) | (carry ? 0x80 : 0));
      break;
    }
    case 0x27: decimal_adjust(); break;                   // DAA
    case 0x2F: A = static_cast<std::uint8_t>(~A); break;  // CMA
    case 0x37: CF = true; break;                          // STC
    case 0x3F: CF = !CF; break;                           // CMC
    case 0x08: double_subtract(); break;                  // DSUB
    case 0x10:                                            // ARHL: HL shifted right, its sign kept
      CF = (L & 1) != 0;
      set_hl(static_cast<std::uint16_t>((hl() & 0x8000) | (hl() >> 1)));
      break;
    case 0x18: { // RDEL: DE rotated left through the carry
      const std::uint16_t before = de();
      const auto after = static_cast<std::uint16_t>((before << 1) | (CF ? 1 : 0));
      CF = (before & 0x8000) != 0;
      VF = ((before ^ after) & 0x8000) != 0;
      set_de(after);
      break;
    }
    case 0x20: A = read_interrupt_mask(); break;                               // RIM
    case 0x30: set_interrupt_mask(A); break;                                   // SIM
    case 0x28: set_de(static_cast<std::uint16_t>(hl() + next_byte())); break;  // LDHI
    case 0x38: set_de(static_cast<std::uint16_t>(SP + next_byte())); break;    // LDSI
    default: break;                                                            // NOP
    }
  }

  // Opcodes C0 to FF. Returns the T-states a condition that holds adds.
  std::uint32_t execute_high(std::uint8_t opcode, int destination, int pair_index) {
    switch (opcode & 7) {
    case 0: // RNZ, RZ...
      if (!condition(destination)) {
        return 0;
      }
      PC = pop();
      return i8085_detail::kReturnTaken;
    case 2: return jump_if(condition(destination));
    case 4: return call_if(condition(destination));
    case 6: alu(destination, next_byte()); return 0;
    case 7: // RST
      push(PC);
      PC = opcode & 0x38;
      return 0;
    default: break;
    }
    if ((opcode & 0xCF) == 0xC1) { // POP
      const std::uint16_t value = pop();
      if (pair_index == 3) {
        A = static_cast<std::uint8_t>(value >> 8);
        set_psw(static_cast<std::uint8_t>(value & 0xFF));
      } else {
        put_pair(pair_index, value);
      }
      return 0;
    }
    if ((opcode & 0xCF) == 0xC5) { // PUSH
      push(pair_index == 3 ? pair(A, psw()) : get_pair(pair_index));
      return 0;
    }
    switch (opcode) {
    case 0xC3: return jump_if(true);  // JMP
    case 0xCD: return call_if(true);  // CALL
    case 0xDD: return jump_if(!KF);   // JNK
    case 0xFD: return jump_if(KF);    // JK
    case 0xC9: PC = pop(); break;     // RET
    case 0xCB:                        // RSTV: to 0040 on an overflow
      if (VF) {
        push(PC);
        PC = 0x40;
        return i8085_detail::kReturnTaken;
      }
      break;
    case 0xD3: link_.output(next_byte(), A); break;  // OUT
    case 0xDB: A = link_.input(next_byte()); break;  // IN
    case 0xD9: write_word(de(), hl()); break;        // SHLX
    case 0xED: set_hl(read_word(de())); break;       // LHLX
    case 0xE3: {                                     // XTHL
      const std::uint16_t value = read_word(SP);
      write_word(SP, hl());
      set_hl(value);
      break;
    }
    case 0xE9: PC = hl(); break; // PCHL
    case 0xEB: {                 // XCHG
      const std::uint16_t value = de();
      set_de(hl());
      set_hl(value);
      break;
    }
    case 0xF9: SP = hl(); break;    // SPHL
    case 0xF3: IFF = false; break;  // DI
    case 0xFB:                      // EI
      IFF = true;
      delay_ = 1;
      break;
    default: break;
    }
    return 0;
  }

  struct BeforeTrap {
    bool known = false;
    bool enabled = false;
  };

  Link& link_;
  std::uint8_t masks_ = kAllMasks;
  bool trap_ = false;
  bool trap_pending_ = false;
  bool rst75_ = false;
  bool rst75_pending_ = false;
  bool rst65_ = false;
  bool rst55_ = false;
  bool intr_ = false;
  std::uint8_t intr_opcode_ = 0xFF;
  BeforeTrap before_trap_;
  int delay_ = 0; // instructions until interrupts are looked at again, after EI
  bool in_interrupt_ = false;
};

} // namespace vitrine::devices
