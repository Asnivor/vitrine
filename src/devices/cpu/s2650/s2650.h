// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Juergen Buchmueller
// Derived from: MAME @ db241df3f0 src/devices/cpu/s2650/s2650.cpp (the instructions, their flags and their timing)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew as a C++ class template over
// the machine's bus (no virtual calls), decoded by field, savestates in Vitrine's archive.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace vitrine::devices {

// The Signetics 2650, an instruction at a time.
//
// The address space is four pages of 8K: relative addresses, and the absolute ones of the instructions that move data,
// stay in the page of the instruction, and only branches and indirect addresses reach the whole 32K. The return
// addresses are in a stack of eight inside the chip. R1 to R3 are there twice; PSL's RS bit chooses the set.
//
// Link is the machine's bus, called directly (no virtual dispatch):
//
//   void instruction_start(std::uint16_t pc, bool interrupt);  // before each opcode's fetch
//   std::uint8_t fetch(std::uint16_t address);                 // the opcode and its operands
//   std::uint8_t read(std::uint16_t address);
//   void write(std::uint16_t address, std::uint8_t value);
//   std::uint8_t read_port(int port); void write_port(int port, std::uint8_t value);  // REDE and WRTE: 0 to 255
//   std::uint8_t read_control(); void write_control(std::uint8_t value);              // REDC and WRTC
//   std::uint8_t read_data(); void write_data(std::uint8_t value);                    // REDD and WRTD
//   bool sense(); void flag_changed(bool level);
//   bool interrupt_request();                 // INTREQ, true when it is asserted
//   std::uint8_t interrupt_vector();          // on the bus at INTACK: a ZBSR's operand
//
// Times are in clocks, three to a processor cycle.
template <class Link>
class S2650 {
public:
  // The lower status byte: the condition code, inter-digit carry, register select, with carry, overflow, logical
  // compare and carry.
  static constexpr std::uint8_t kConditionCode = 0xC0;
  static constexpr std::uint8_t kInterDigitCarry = 0x20;
  static constexpr std::uint8_t kRegisterSelect = 0x10;
  static constexpr std::uint8_t kWithCarry = 0x08;
  static constexpr std::uint8_t kOverflow = 0x04;
  static constexpr std::uint8_t kLogicalCompare = 0x02;
  static constexpr std::uint8_t kCarry = 0x01;
  // The upper one: sense, flag, interrupt inhibit, two bits that aren't there, and the stack pointer.
  static constexpr std::uint8_t kSense = 0x80;
  static constexpr std::uint8_t kFlag = 0x40;
  static constexpr std::uint8_t kInterruptInhibit = 0x20;
  static constexpr std::uint8_t kUnused = 0x18;
  static constexpr std::uint8_t kStackPointer = 0x07;

  explicit S2650(Link& link) : link_(link) {}

  std::array<std::uint8_t, 7> R{}; // R0, the set of R1 to R3 in use, and the other one
  std::uint8_t PSL = 0;
  std::uint16_t PC = 0;
  std::array<std::uint16_t, 8> RAS{};
  bool Halted = false;

  // The upper status byte as the program sees it.
  [[nodiscard]] std::uint8_t psu() const {
    return static_cast<std::uint8_t>((psu_ & ~kSense) | (link_.sense() ? kSense : 0));
  }
  void set_psu(std::uint8_t value) {
    const bool flag_moved = ((psu_ ^ value) & kFlag) != 0;
    psu_ = static_cast<std::uint8_t>(value & ~(kSense | kUnused));
    if (flag_moved) {
      link_.flag_changed((psu_ & kFlag) != 0);
    }
  }
  void set_psl(std::uint8_t value) {
    if (((PSL ^ value) & kRegisterSelect) != 0) {
      for (std::size_t index = 1; index < 4; ++index) {
        std::swap(R[index], R[index + 3]);
      }
    }
    PSL = value;
  }

  void power_on() {
    R.fill(0);
    RAS.fill(0);
    PSL = 0;
    psu_ = 0;
    link_.flag_changed(false);
    reset();
  }
  // The RESET line: the program starts at 0 with interrupts allowed. The rest keeps what it had.
  void reset() {
    PC = 0;
    Halted = false;
    psu_ &= static_cast<std::uint8_t>(~kInterruptInhibit);
  }

  // Runs one instruction, or takes an interrupt first, and returns its clocks. A halted CPU waits a cycle.
  int step() {
    clocks_ = 0;
    bool interrupt = false;
    if ((psu_ & kInterruptInhibit) == 0 && link_.interrupt_request()) {
      Halted = false;
      const std::uint8_t vector = link_.interrupt_vector();
      clocks_ += kThreeCycles;
      call(zero_relative(vector));
      psu_ |= kInterruptInhibit;
      interrupt = true;
    }
    if (Halted) {
      return kCycle;
    }
    link_.instruction_start(PC, interrupt);
    execute(next_byte());
    return clocks_;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("S2650", 1, [&] {
      archive.sync_array("r", std::span(R));
      archive.sync("psl", PSL);
      archive.sync("psu", psu_);
      archive.sync("pc", PC);
      archive.sync_array("ras", std::span(RAS));
      archive.sync("halted", Halted);
    });
  }

private:
  static constexpr std::uint16_t kPage = 0x6000;
  static constexpr std::uint16_t kInPage = 0x1FFF;
  static constexpr std::uint16_t kAddress = 0x7FFF;
  static constexpr std::uint8_t kIndirect = 0x80;
  static constexpr int kCycle = 3;
  static constexpr int kTwoCycles = 2 * kCycle;
  static constexpr int kThreeCycles = 3 * kCycle;
  static constexpr int kFourCycles = 4 * kCycle;

  // ---- addresses ----
  [[nodiscard]] static std::uint16_t in_page(std::uint16_t page_of, int address) {
    return static_cast<std::uint16_t>((page_of & kPage) | (address & kInPage));
  }
  std::uint8_t next_byte() {
    const std::uint8_t value = link_.fetch(PC);
    PC = in_page(PC, PC + 1);
    return value;
  }
  // The seven-bit offset of a relative address.
  [[nodiscard]] static int offset_of(std::uint8_t operand) {
    return (operand & 0x40) != 0 ? (operand & 0x7F) - 0x80 : operand & 0x7F;
  }
  std::uint16_t indirect(std::uint16_t address, bool wanted) {
    if (!wanted) {
      return address;
    }
    clocks_ += kTwoCycles;
    const std::uint8_t high = link_.read(address);
    const std::uint8_t low = link_.read(in_page(address, address + 1));
    return static_cast<std::uint16_t>(((high << 8) | low) & kAddress);
  }
  std::uint16_t relative() {
    const std::uint8_t operand = next_byte();
    return indirect(in_page(PC, PC + offset_of(operand)), (operand & kIndirect) != 0);
  }
  std::uint16_t zero_relative(std::uint8_t operand) {
    return indirect(in_page(0, offset_of(operand)), (operand & kIndirect) != 0);
  }
  // The absolute address of an instruction that moves data. With an index `reg` becomes R0, which is then the
  // register that takes part.
  std::uint16_t absolute(std::size_t& reg) {
    const std::uint8_t high = next_byte();
    const std::uint8_t low = next_byte();
    const std::uint16_t base = indirect(in_page(PC, (high << 8) | low), (high & kIndirect) != 0);
    const int mode = (high >> 5) & 3;
    if (mode == 0) {
      return base;
    }
    if (mode == 1) {
      ++R[reg];
    } else if (mode == 2) {
      --R[reg];
    }
    const std::uint8_t index = R[reg];
    reg = 0;
    return in_page(base, base + index);
  }
  std::uint16_t branch_address() {
    const std::uint8_t high = next_byte();
    const std::uint8_t low = next_byte();
    return indirect(static_cast<std::uint16_t>(((high << 8) | low) & kAddress), (high & kIndirect) != 0);
  }

  // ---- branches ----
  void call(std::uint16_t address) {
    set_stack_pointer(psu_ + 1);
    RAS[static_cast<std::size_t>(psu_ & kStackPointer)] = PC;
    PC = address;
  }
  void set_stack_pointer(int value) {
    psu_ = static_cast<std::uint8_t>((psu_ & ~kStackPointer) | (value & kStackPointer));
  }
  void branch(bool taken, bool absolute_address, bool subroutine) {
    if (!taken) {
      PC = in_page(PC, PC + (absolute_address ? 2 : 1));
      return;
    }
    const std::uint16_t address = absolute_address ? branch_address() : relative();
    if (subroutine) {
      call(address);
    } else {
      PC = address;
    }
  }
  void indexed_branch(bool subroutine) {
    const auto address = static_cast<std::uint16_t>((branch_address() + R[3]) & kAddress);
    if (subroutine) {
      call(address);
    } else {
      PC = address;
    }
  }
  void return_if(bool taken, bool enable_interrupts) {
    if (!taken) {
      return;
    }
    PC = RAS[static_cast<std::size_t>(psu_ & kStackPointer)];
    set_stack_pointer(psu_ - 1);
    if (enable_interrupts) {
      psu_ &= static_cast<std::uint8_t>(~kInterruptInhibit);
    }
  }
  // The condition in an opcode: 0 to 2 are values of the condition code, 3 is always.
  [[nodiscard]] bool condition(std::size_t value) const { return value == 3 || (PSL >> 6) == static_cast<int>(value); }

  // ---- arithmetic ----
  void set_condition(std::uint8_t result) {
    const int code = result == 0 ? 0 : (result & 0x80) != 0 ? 0x80 : 0x40;
    PSL = static_cast<std::uint8_t>((PSL & ~kConditionCode) | code);
  }
  void test_bits(std::uint8_t value, std::uint8_t mask) {
    PSL = static_cast<std::uint8_t>((PSL & ~kConditionCode) | ((value & mask) == mask ? 0 : 0x80));
  }
  void add(std::uint8_t& target, std::uint8_t value, bool carry_in) {
    const std::uint8_t before = target;
    const int sum = before + value + (carry_in ? 1 : 0);
    target = static_cast<std::uint8_t>(sum);
    PSL &= static_cast<std::uint8_t>(~(kCarry | kOverflow | kInterDigitCarry));
    PSL |= static_cast<std::uint8_t>((sum > 0xFF ? kCarry : 0) |
                                     (((before ^ value ^ target) & 0x10) != 0 ? kInterDigitCarry : 0) |
                                     (((before ^ target) & (value ^ target) & 0x80) != 0 ? kOverflow : 0));
    set_condition(target);
  }
  void compare(std::uint8_t left, std::uint8_t right) {
    const bool logical = (PSL & kLogicalCompare) != 0;
    const int difference = logical ? left - right : static_cast<std::int8_t>(left) - static_cast<std::int8_t>(right);
    PSL = static_cast<std::uint8_t>((PSL & ~kConditionCode) | (difference == 0 ? 0 : difference < 0 ? 0x80 : 0x40));
  }
  void rotate(std::uint8_t& target, bool left) {
    const std::uint8_t before = target;
    const bool out = (before & (left ? 0x80 : 0x01)) != 0;
    const bool through_carry = (PSL & kWithCarry) != 0;
    const bool in = through_carry ? (PSL & kCarry) != 0 : out;
    target = static_cast<std::uint8_t>(left ? (before << 1) | (in ? 0x01 : 0) : (before >> 1) | (in ? 0x80 : 0));
    PSL &= static_cast<std::uint8_t>(~kOverflow);
    PSL |= static_cast<std::uint8_t>(((before ^ target) & 0x80) != 0 ? kOverflow : 0);
    if (through_carry) {
      PSL &= static_cast<std::uint8_t>(~(kCarry | kInterDigitCarry));
      PSL |= static_cast<std::uint8_t>((out ? kCarry : 0) | (target & kInterDigitCarry));
    }
    set_condition(target);
  }
  void decimal_adjust(std::uint8_t& target) {
    if ((PSL & kCarry) == 0) {
      target = static_cast<std::uint8_t>(target + 0xA0);
    }
    if ((PSL & kInterDigitCarry) == 0) {
      target = static_cast<std::uint8_t>((target & 0xF0) | ((target + 0x0A) & 0x0F));
    }
    set_condition(target);
  }

  // LOD, EOR, AND, IOR, ADD, SUB, (STR) and COM, by the opcode's upper three bits.
  enum Operation { kLoad, kExclusiveOr, kAnd, kInclusiveOr, kAdd, kSubtract, kStore, kCompare };
  void operate(int operation, std::uint8_t& target, std::uint8_t value) {
    switch (operation) {
    case kLoad:
      target = value;
      set_condition(target);
      break;
    case kExclusiveOr:
      target ^= value;
      set_condition(target);
      break;
    case kAnd:
      target &= value;
      set_condition(target);
      break;
    case kInclusiveOr:
      target |= value;
      set_condition(target);
      break;
    case kAdd:
      add(target, value, (PSL & kWithCarry) != 0 && (PSL & kCarry) != 0);
      break;
    case kSubtract: // the carry is a borrow turned round
      add(target, static_cast<std::uint8_t>(~value), (PSL & kWithCarry) == 0 || (PSL & kCarry) != 0);
      break;
    case kCompare:
      compare(target, value);
      break;
    default:
      break;
    }
  }

  // ---- the instructions ----
  void execute(std::uint8_t opcode) {
    const int operation = opcode >> 5;
    std::size_t reg = opcode & 3;
    switch ((opcode >> 2) & 7) {
    case 0: // with register zero
      clocks_ += kTwoCycles;
      if (opcode == 0x40) {
        Halted = true;
      } else if (operation == kStore) {
        if (reg != 0) { // C0 is NOP
          R[reg] = R[0];
          set_condition(R[reg]);
        }
      } else {
        operate(operation, R[0], R[reg]);
      }
      break;
    case 1: // immediate
      clocks_ += kTwoCycles;
      if (operation != kStore) {
        operate(operation, R[reg], next_byte());
      }
      break;
    case 2: { // relative
      clocks_ += kThreeCycles;
      const std::uint16_t address = relative();
      if (operation == kStore) {
        link_.write(address, R[reg]);
      } else {
        operate(operation, R[reg], link_.read(address));
      }
      break;
    }
    case 3: { // absolute
      clocks_ += kFourCycles;
      const std::uint16_t address = absolute(reg);
      if (operation == kStore) {
        link_.write(address, R[reg]);
      } else {
        operate(operation, R[reg], link_.read(address));
      }
      break;
    }
    case 4:
      execute_one_byte(opcode, reg);
      break;
    case 5:
      execute_two_bytes(opcode, reg);
      break;
    case 6:
      execute_branch(operation, reg, false);
      break;
    default:
      execute_branch(operation, reg, true);
      break;
    }
  }

  // 10 to 13, 30 to 33 and so on.
  void execute_one_byte(std::uint8_t opcode, std::size_t reg) {
    clocks_ += kTwoCycles;
    switch (opcode & 0xFC) {
    case 0x10:
      if (opcode == 0x12) { // SPSU
        R[0] = psu();
        set_condition(R[0]);
      } else if (opcode == 0x13) { // SPSL
        R[0] = PSL;
        set_condition(R[0]);
      }
      break;
    case 0x30:
      R[reg] = link_.read_control();
      set_condition(R[reg]);
      break;
    case 0x50:
      rotate(R[reg], false);
      break;
    case 0x70:
      R[reg] = link_.read_data();
      set_condition(R[reg]);
      break;
    case 0x90:
      if (opcode == 0x92) { // LPSU
        set_psu(R[0]);
      } else if (opcode == 0x93) { // LPSL
        set_psl(R[0]);
      }
      break;
    case 0xB0:
      link_.write_control(R[reg]);
      break;
    case 0xD0:
      rotate(R[reg], true);
      break;
    case 0xF0:
      link_.write_data(R[reg]);
      break;
    default:
      break;
    }
  }

  // 14 to 17, 34 to 37 and so on: the returns, extended I/O and the status register.
  void execute_two_bytes(std::uint8_t opcode, std::size_t reg) {
    clocks_ += kThreeCycles;
    switch (opcode & 0xFC) {
    case 0x14:
      return_if(condition(reg), false);
      break;
    case 0x34:
      return_if(condition(reg), true);
      break;
    case 0x54:
      R[reg] = link_.read_port(next_byte());
      set_condition(R[reg]);
      break;
    case 0x74: {
      const std::uint8_t mask = next_byte();
      if (reg == 0) { // CPSU, CPSL, PPSU, PPSL
        set_psu(static_cast<std::uint8_t>(psu_ & ~mask));
      } else if (reg == 1) {
        set_psl(static_cast<std::uint8_t>(PSL & ~mask));
      } else if (reg == 2) {
        set_psu(static_cast<std::uint8_t>(psu_ | mask));
      } else {
        set_psl(static_cast<std::uint8_t>(PSL | mask));
      }
      break;
    }
    case 0x94:
      decimal_adjust(R[reg]);
      break;
    case 0xB4:
      if (reg < 2) {                           // TPSU, TPSL
        const std::uint8_t mask = next_byte(); // before the sense pin is looked at, which may change meanwhile
        test_bits(reg == 0 ? psu() : PSL, mask);
      }
      break;
    case 0xD4: {
      const std::uint8_t port = next_byte();
      link_.write_port(port, R[reg]);
      break;
    }
    case 0xF4:
      test_bits(R[reg], next_byte());
      break;
    default:
      break;
    }
  }

  void execute_branch(int operation, std::size_t reg, bool absolute_address) {
    clocks_ += kThreeCycles;
    switch (operation) {
    case 0: // BCT
      branch(condition(reg), absolute_address, false);
      break;
    case 1: // BST
      branch(condition(reg), absolute_address, true);
      break;
    case 2: // BRN
      branch(R[reg] != 0, absolute_address, false);
      break;
    case 3: // BSN
      branch(R[reg] != 0, absolute_address, true);
      break;
    case 4: // BCF, and ZBRR or BXA
    case 5: // BSF, and ZBSR or BSXA
      if (reg != 3) {
        branch(!condition(reg), absolute_address, operation == 5);
      } else if (absolute_address) {
        indexed_branch(operation == 5);
      } else {
        const std::uint16_t address = zero_relative(next_byte());
        if (operation == 5) {
          call(address);
        } else {
          PC = address;
        }
      }
      break;
    case 6: // BIR
      branch(++R[reg] != 0, absolute_address, false);
      break;
    default: // BDR
      branch(--R[reg] != 0, absolute_address, false);
      break;
    }
  }

  Link& link_;
  std::uint8_t psu_ = 0; // without the sense bit, which is a pin
  int clocks_ = 0;       // of the instruction so far (not state)
};

} // namespace vitrine::devices
