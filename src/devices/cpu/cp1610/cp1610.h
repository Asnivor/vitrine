// SPDX-License-Identifier: BSD-3-Clause AND MIT AND GPL-3.0-or-later
// copyright-holders:Frank Palazzolo
// Derived from: MAME @ db241df3f0 src/devices/cpu/cp1610/cp1610.cpp (the instructions, their flags and their timing)
// Derived from: BizHawk @ b30494f03b
//               src/BizHawk.Emulation.Cores/CPUs/CP1610/CP1610.Execute.cs (MIT; what may be interrupted)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew as a C++ class template over
// the machine's bus (no virtual calls), decoded by field, savestates in Vitrine's archive.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// General Instrument's CP1610, an instruction at a time: 16 bits wide, with addresses of 64K words. An instruction's
// first word uses ten bits, so the ROMs may be that narrow.
//
// R7 is the program counter and R6 the stack pointer, which counts up. R4 and R5 count up when they are used as an
// address. SDBD makes the next instruction take its operand from two bytes instead of from a word.
//
// Link is the machine's bus, called directly (no virtual dispatch):
//
//   void instruction_start(std::uint16_t pc, bool interrupt);  // before each instruction's fetch
//   std::uint16_t fetch(std::uint16_t address);                // the instruction's own words
//   std::uint16_t read(std::uint16_t address);
//   void write(std::uint16_t address, std::uint16_t value);
//   bool external_branch(int condition);     // BEXT: EBCI, for the four EBCA lines
//   std::uint16_t start_address();           // on the bus when the reset ends
//   bool interrupt_request();                // INTRM, the maskable one: true while it is asserted
//   std::uint16_t interrupt_address();       // acknowledges it, and gives the routine's address
//   void terminate_interrupt();              // TCI
//
// A machine whose video takes the bus (BUSRQ) lets go of the CPU only where interruptible() says so.
template <class Link>
class Cp1610 {
public:
  static constexpr std::size_t kSp = 6;
  static constexpr std::size_t kPc = 7;

  explicit Cp1610(Link& link) : link_(link) {}

  std::array<std::uint16_t, 8> R{};
  bool FlagS = false;
  bool FlagZ = false;
  bool FlagO = false;
  bool FlagC = false;
  bool FlagI = false; // interrupts are allowed
  bool FlagD = false; // SDBD was the last instruction
  bool Halted = false;

  // The status as GSWD and RSWD have it.
  [[nodiscard]] std::uint8_t status() const {
    return static_cast<std::uint8_t>((FlagS ? 0x80 : 0) | (FlagZ ? 0x40 : 0) | (FlagO ? 0x20 : 0) | (FlagC ? 0x10 : 0));
  }
  void set_status(std::uint8_t value) {
    FlagS = (value & 0x80) != 0;
    FlagZ = (value & 0x40) != 0;
    FlagO = (value & 0x20) != 0;
    FlagC = (value & 0x10) != 0;
  }

  // Whether an interrupt, or a bus request, may come before the next instruction.
  [[nodiscard]] bool interruptible() const { return interruptible_; }

  void power_on() {
    R.fill(0);
    set_status(0);
    reset();
  }
  // MSYNC: the program starts where the machine says. The rest keeps what it had.
  void reset() {
    R[kPc] = link_.start_address();
    FlagI = false;
    FlagD = false;
    Halted = false;
    interruptible_ = false;
  }

  // Runs one instruction, or takes an interrupt, and returns its cycles: a cycle is two of the chip's clocks.
  int step() {
    if (interruptible_ && FlagI && link_.interrupt_request()) {
      // What PSHR R7 does from its fifth cycle, and the address
      push(R[kPc]);
      R[kPc] = link_.interrupt_address();
      interruptible_ = false;
      entered_ = true;
      return kInterruptCycles;
    }
    if (Halted) {
      return kControlCycles;
    }
    link_.instruction_start(R[kPc], entered_);
    entered_ = false;
    const bool two_bytes = FlagD;
    FlagD = false;
    interruptible_ = true;
    return execute(next_word() & kOpcode, two_bytes);
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("CP1610", 1, [&] {
      archive.sync_array("r", std::span(R));
      archive.sync("s", FlagS);
      archive.sync("z", FlagZ);
      archive.sync("o", FlagO);
      archive.sync("c", FlagC);
      archive.sync("i", FlagI);
      archive.sync("d", FlagD);
      archive.sync("halted", Halted);
      archive.sync("interruptible", interruptible_);
      archive.sync("entered", entered_);
    });
  }

private:
  static constexpr std::uint16_t kOpcode = 0x3FF;
  static constexpr std::uint16_t kSign = 0x8000;
  static constexpr int kInterruptCycles = 7;
  static constexpr int kControlCycles = 4;
  static constexpr int kJumpCycles = 12;
  static constexpr int kRegisterCycles = 6;
  static constexpr int kTwiceCycles = 8;
  static constexpr int kBranchCycles = 7;
  static constexpr int kTakenCycles = 2; // more

  // The operations of the upper seven groups, on a register or on memory.
  enum Operation { kStore = 1, kMove, kAdd, kSubtract, kCompare, kAnd, kExclusiveOr };

  std::uint16_t next_word() {
    const std::uint16_t value = link_.fetch(R[kPc]);
    ++R[kPc];
    return value;
  }
  void push(std::uint16_t value) {
    link_.write(R[kSp], value);
    ++R[kSp];
  }
  void not_interruptible() { interruptible_ = false; }

  void set_sign_and_zero(std::uint16_t value) {
    FlagS = (value & kSign) != 0;
    FlagZ = value == 0;
  }
  // The shifts to the right and SWAP take the sign from the lower byte.
  void set_byte_sign_and_zero(std::uint16_t value) {
    FlagS = (value & 0x80) != 0;
    FlagZ = value == 0;
  }
  std::uint16_t add(std::uint16_t left, std::uint16_t right, int carry) {
    const std::uint32_t sum = std::uint32_t{left} + right + static_cast<std::uint32_t>(carry);
    const auto result = static_cast<std::uint16_t>(sum);
    FlagC = sum > 0xFFFF;
    FlagO = ((left ^ result) & (right ^ result) & kSign) != 0;
    set_sign_and_zero(result);
    return result;
  }

  void operate(int operation, std::size_t target, std::uint16_t value) {
    switch (operation) {
    case kMove:
      R[target] = value;
      break;
    case kAdd:
      R[target] = add(R[target], value, 0);
      break;
    case kSubtract:
      R[target] = add(R[target], static_cast<std::uint16_t>(~value), 1);
      break;
    case kCompare:
      (void)add(R[target], static_cast<std::uint16_t>(~value), 1);
      break;
    case kAnd:
      R[target] &= value;
      set_sign_and_zero(R[target]);
      break;
    default:
      R[target] ^= value;
      set_sign_and_zero(R[target]);
      break;
    }
  }

  int execute(int opcode, bool two_bytes) {
    const auto first = static_cast<std::size_t>((opcode >> 3) & 7);
    const auto second = static_cast<std::size_t>(opcode & 7);
    if (opcode >= 0x240) {
      return with_memory((opcode >> 6) & 7, first, second, two_bytes);
    }
    if (opcode >= 0x200) {
      return branch(opcode);
    }
    if (opcode >= 0x080) { // MOVR to XORR: the operations' numbers are the same as with memory
      const std::uint16_t value = R[first];
      const int operation = opcode >> 6;
      operate(operation, second, value);
      if (operation == kMove) {
        set_sign_and_zero(value);
        return kRegisterCycles + (second >= kSp ? 1 : 0);
      }
      return kRegisterCycles;
    }
    if (opcode >= 0x040) {
      return shift(first, static_cast<std::size_t>(opcode & 3), (opcode & 4) != 0);
    }
    return first == 0 ? control(opcode) : with_register(first, second);
  }

  // 000 to 007.
  int control(int opcode) {
    if (opcode != 4) {
      not_interruptible();
    }
    switch (opcode) {
    case 0:
      Halted = true;
      break;
    case 1:
      FlagD = true;
      break;
    case 2:
      FlagI = true;
      break;
    case 3:
      FlagI = false;
      break;
    case 4:
      return jump();
    case 5:
      link_.terminate_interrupt();
      break;
    default:
      FlagC = opcode == 7;
      break;
    }
    return kControlCycles;
  }
  // J, JE, JD and JSR, JSRE, JSRD, by the register for the return address and what becomes of the interrupts.
  int jump() {
    const std::uint16_t high = next_word();
    const std::uint16_t low = next_word();
    const auto link_register = static_cast<std::size_t>(((high >> 8) & 3) + 4);
    if (link_register != kPc) {
      R[link_register] = R[kPc];
    }
    if ((high & 3) == 1) {
      FlagI = true;
    } else if ((high & 3) == 2) {
      FlagI = false;
    }
    R[kPc] = static_cast<std::uint16_t>(((high & 0xFC) << 8) | (low & kOpcode));
    return kJumpCycles;
  }

  // 008 to 03F.
  int with_register(std::size_t operation, std::size_t reg) {
    std::uint16_t& target = R[reg];
    switch (operation) {
    case 1: // INCR
      ++target;
      set_sign_and_zero(target);
      break;
    case 2: // DECR
      --target;
      set_sign_and_zero(target);
      break;
    case 3: // COMR
      target = static_cast<std::uint16_t>(~target);
      set_sign_and_zero(target);
      break;
    case 4: // NEGR
      target = add(0, static_cast<std::uint16_t>(~target), 1);
      break;
    case 5: // ADCR
      target = add(target, 0, FlagC ? 1 : 0);
      break;
    case 6: // GSWD; then NOP, and SIN, whose pin (PCIT) no machine here has wired
      if (reg < 4) {
        target = static_cast<std::uint16_t>((status() << 8) | status());
      }
      break;
    default: // RSWD
      set_status(static_cast<std::uint8_t>(target));
      break;
    }
    return kRegisterCycles;
  }

  // 040 to 07F: SWAP, SLL, RLC, SLLC, SLR, SAR, RRC and SARC, by one place or two. By two, the overflow flag is a
  // second carry.
  int shift(std::size_t operation, std::size_t reg, bool twice) {
    not_interruptible();
    const std::uint16_t before = R[reg];
    const int places = twice ? 2 : 1;
    // What comes in at the end that empties
    const int in_left = twice ? (FlagC ? 2 : 0) | (FlagO ? 1 : 0) : (FlagC ? 1 : 0);
    const int in_right = twice ? (FlagC ? 0x4000 : 0) | (FlagO ? 0x8000 : 0) : (FlagC ? 0x8000 : 0);
    const int sign = (before & kSign) == 0 ? 0 : twice ? 0xC000 : 0x8000;
    int result = 0;
    switch (operation) {
    case 0:
      result = (before << 8) | (twice ? before & 0xFF : before >> 8);
      break;
    case 1:
    case 3:
      result = before << places;
      break;
    case 2:
      result = (before << places) | in_left;
      break;
    case 4:
      result = before >> places;
      break;
    case 5:
    case 7:
      result = (before >> places) | sign;
      break;
    default:
      result = (before >> places) | in_right;
      break;
    }
    R[reg] = static_cast<std::uint16_t>(result);
    if (operation == 2 || operation == 3) {
      FlagC = (before & kSign) != 0;
      FlagO = twice ? (before & 0x4000) != 0 : FlagO;
    } else if (operation >= 6) {
      FlagC = (before & 1) != 0;
      FlagO = twice ? (before & 2) != 0 : FlagO;
    }
    if (operation >= 1 && operation <= 3) {
      set_sign_and_zero(R[reg]);
    } else {
      set_byte_sign_and_zero(R[reg]);
    }
    return twice ? kTwiceCycles : kRegisterCycles;
  }

  [[nodiscard]] bool condition(int number) const {
    bool met = true;
    switch (number & 7) {
    case 1:
      met = FlagC;
      break;
    case 2:
      met = FlagO;
      break;
    case 3:
      met = !FlagS;
      break;
    case 4:
      met = FlagZ;
      break;
    case 5:
      met = FlagS != FlagO;
      break;
    case 6:
      met = FlagZ || FlagS != FlagO;
      break;
    case 7:
      met = FlagS != FlagC;
      break;
    default:
      break;
    }
    return met != ((number & 8) != 0);
  }
  int branch(int opcode) {
    const std::uint16_t offset = next_word();
    const bool taken = (opcode & 0x10) != 0 ? link_.external_branch(opcode & 0x0F) : condition(opcode & 0x0F);
    if (!taken) {
      return kBranchCycles;
    }
    R[kPc] = static_cast<std::uint16_t>(R[kPc] + ((opcode & 0x20) != 0 ? offset ^ 0xFFFF : offset));
    return kBranchCycles + kTakenCycles;
  }

  // 240 to 3FF: MVO, MVI, ADD, SUB, CMP, AND and XOR. `mode` is the register with the address, or 0 for an address in
  // the instruction, and so 7 is an operand in the instruction.
  int with_memory(int operation, std::size_t mode, std::size_t reg, bool two_bytes) {
    constexpr int kDirectCycles = 2; // more
    constexpr int kStackCycles = 3;
    constexpr int kTwoBytesCycles = 2;
    constexpr int kReadCycles = 8;
    constexpr int kWriteCycles = 9;
    if (operation == kStore) {
      not_interruptible();
      const std::uint16_t value = R[reg];
      if (mode == 0) {
        link_.write(next_word(), value);
        return kWriteCycles + kDirectCycles;
      }
      link_.write(R[mode], value);
      count_up(mode);
      return kWriteCycles;
    }
    if (mode == 0) {
      operate(operation, reg, link_.read(next_word()));
      return kReadCycles + kDirectCycles;
    }
    int cycles = kReadCycles;
    if (mode == kSp) {
      --R[kSp];
      cycles += kStackCycles;
    }
    std::uint16_t value = load(mode);
    if (two_bytes) {
      // R1 to R3 stay where they are, so that both bytes are the same one
      value = static_cast<std::uint16_t>((value & 0xFF) | (load(mode) << 8));
      cycles += kTwoBytesCycles;
    }
    operate(operation, reg, value);
    return cycles;
  }
  std::uint16_t load(std::size_t mode) {
    if (mode == kPc) {
      return next_word();
    }
    const std::uint16_t value = link_.read(R[mode]);
    if (mode != kSp) {
      count_up(mode);
    }
    return value;
  }
  void count_up(std::size_t mode) {
    if (mode >= 4) {
      ++R[mode];
    }
  }

  Link& link_;
  bool interruptible_ = false; // the instruction before this one lets an interrupt in after it
  bool entered_ = false;       // the next instruction is an interrupt routine's first
};

} // namespace vitrine::devices
