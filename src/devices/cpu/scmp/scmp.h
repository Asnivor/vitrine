// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Miodrag Milanovic
// Derived from: MAME @ db241df3f0 src/devices/cpu/scmp/scmp.cpp (the instructions and their timing)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew as a C++ class template over
// the machine's bus (no virtual calls), with the decimal adder's half carry and IEN's delay put right, savestates in
// Vitrine's archive.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// National Semiconductor's SC/MP (ISP-8A/500, ISP-8A/600 and INS8060), an instruction at a time.
//
// The address space is sixteen pages of 4K: address arithmetic never carries into the upper four bits. The program
// counter is stepped before each fetch, so a jump goes to the byte after the address it computes. There is no stack:
// XPPC exchanges the program counter with a pointer.
//
// Link is the machine's bus, called directly (no virtual dispatch):
//
//   void instruction_start(std::uint16_t pc, bool interrupt);  // before each opcode's fetch
//   std::uint8_t fetch(std::uint16_t address);                 // the opcode
//   std::uint8_t read(std::uint16_t address);                  // its operand, and data
//   void write(std::uint16_t address, std::uint8_t value);
//   bool sense_a(); bool sense_b();                            // sense A is the interrupt line too
//   void flags_changed(std::uint8_t flags);                    // the pins of flags 0 to 2
//   bool serial_in(); void serial_out(bool level);
//   void halt_pulse();                                         // HALT only signals: the machine may stop the CPU
//
// Times are in microcycles: two clocks of the SC/MP II's input frequency divided by two, or four of its crystal.
template <class Link>
class Scmp {
public:
  explicit Scmp(Link& link) : link_(link) {}

  std::array<std::uint16_t, 4> P{}; // P[0] is the program counter: the address of the byte last fetched
  std::uint8_t AC = 0;
  std::uint8_t E = 0;
  std::uint8_t SR = 0; // CY/L, OV, SB, SA, IE, F2, F1, F0

  static constexpr std::uint8_t kCarry = 0x80;
  static constexpr std::uint8_t kOverflow = 0x40;
  static constexpr std::uint8_t kSenseB = 0x20;
  static constexpr std::uint8_t kSenseA = 0x10;
  static constexpr std::uint8_t kInterruptEnable = 0x08;
  static constexpr std::uint8_t kFlags = 0x07;

  // The address of the next instruction.
  [[nodiscard]] std::uint16_t next_pc() const { return add(P[0], 1); }
  void set_next_pc(std::uint16_t address) { P[0] = add(address, -1); }

  void reset() {
    P.fill(0);
    AC = 0;
    E = 0;
    SR = 0;
    enable_delay_ = false;
    link_.flags_changed(0);
  }

  // Runs one instruction and returns its microcycles.
  int step() {
    int cycles = 0;
    bool interrupt = false;
    if ((SR & kInterruptEnable) != 0 && !enable_delay_ && link_.sense_a()) {
      SR &= static_cast<std::uint8_t>(~kInterruptEnable);
      exchange_program_counter(3);
      interrupt = true;
      cycles += kInterruptCycles;
    }
    enable_delay_ = false;
    link_.instruction_start(next_pc(), interrupt);
    P[0] = next_pc();
    const std::uint8_t opcode = link_.fetch(P[0]);
    return cycles + ((opcode & 0x80) != 0 ? execute_two_bytes(opcode) : execute_one_byte(opcode));
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("SC/MP", 1, [&] {
      archive.sync_array("p", std::span(P));
      archive.sync("ac", AC);
      archive.sync("e", E);
      archive.sync("sr", SR);
      archive.sync("enable_delay", enable_delay_);
    });
  }

private:
  static constexpr int kInterruptCycles = 7; // as the XPPC 3 it is
  static constexpr std::uint8_t kDisplacementE = 0x80;

  [[nodiscard]] static std::uint16_t add(std::uint16_t address, int offset) {
    return static_cast<std::uint16_t>((address & 0xF000) | ((address + offset) & 0x0FFF));
  }

  std::uint8_t operand() {
    P[0] = next_pc();
    return link_.read(P[0]);
  }

  void exchange_program_counter(std::size_t pointer) {
    const std::uint16_t old = P[0];
    P[0] = P[pointer];
    P[pointer] = old;
  }

  // The address of a memory reference: relative to a pointer, or auto-indexed, when a negative displacement is taken
  // off before the access and a positive one added after it.
  [[nodiscard]] std::uint16_t effective_address(std::uint8_t opcode) {
    const std::uint8_t displacement = operand();
    const auto offset = static_cast<std::int8_t>(displacement == kDisplacementE ? E : displacement);
    std::uint16_t& pointer = P[static_cast<std::size_t>(opcode & 3)];
    const std::uint16_t before = pointer;
    const std::uint16_t after = add(before, offset);
    if ((opcode & 4) == 0) {
      return after;
    }
    pointer = after;
    return offset < 0 ? after : before;
  }

  void add_binary(std::uint8_t value) {
    const int sum = AC + value + ((SR & kCarry) != 0 ? 1 : 0);
    const bool overflow = ((AC ^ sum) & (value ^ sum) & 0x80) != 0;
    AC = static_cast<std::uint8_t>(sum);
    SR = static_cast<std::uint8_t>((SR & ~(kCarry | kOverflow)) | (sum > 0xFF ? kCarry : 0) |
                                   (overflow ? kOverflow : 0));
  }
  void add_decimal(std::uint8_t value) {
    int low = (AC & 0x0F) + (value & 0x0F) + ((SR & kCarry) != 0 ? 1 : 0);
    int high = (AC >> 4) + (value >> 4);
    if (low > 9) {
      low += 6;
      ++high;
    }
    const bool carry = high > 9;
    if (carry) {
      high += 6;
    }
    AC = static_cast<std::uint8_t>((high << 4) | (low & 0x0F));
    SR = static_cast<std::uint8_t>((SR & ~kCarry) | (carry ? kCarry : 0));
  }

  int jump(std::uint8_t opcode, bool taken) {
    constexpr int kNotTaken = 9;
    constexpr int kTaken = 11;
    const auto displacement = static_cast<std::int8_t>(operand());
    if (taken) {
      P[0] = add(P[static_cast<std::size_t>(opcode & 3)], displacement);
    }
    return taken ? kTaken : kNotTaken;
  }

  // The eight operations between the accumulator and a byte: LD, ST (not here), AND, OR, XOR, DAD, ADD and CAD.
  void operate(int operation, std::uint8_t value) {
    switch (operation) {
    case 0:
      AC = value;
      break;
    case 2:
      AC &= value;
      break;
    case 3:
      AC |= value;
      break;
    case 4:
      AC ^= value;
      break;
    case 5:
      add_decimal(value);
      break;
    case 6:
      add_binary(value);
      break;
    case 7:
      add_binary(static_cast<std::uint8_t>(~value));
      break;
    default:
      break;
    }
  }

  int execute_two_bytes(std::uint8_t opcode) {
    constexpr int kStore = 1;
    constexpr std::array<int, 8> kMemoryCycles = {18, 18, 18, 18, 18, 23, 19, 20};
    constexpr std::array<int, 8> kImmediateCycles = {10, 10, 10, 10, 10, 15, 11, 12};
    if (opcode >= 0xC0) {
      const int operation = (opcode >> 3) & 7;
      if ((opcode & 7) == 4) {
        operate(operation, operand());
        return kImmediateCycles[static_cast<std::size_t>(operation)];
      }
      const std::uint16_t address = effective_address(opcode);
      if (operation == kStore) {
        link_.write(address, AC);
      } else {
        operate(operation, link_.read(address));
      }
      return kMemoryCycles[static_cast<std::size_t>(operation)];
    }
    switch (opcode & 0xFC) {
    case 0x8C:
      if (opcode == 0x8F) { // DLY
        const int displacement = operand();
        const int cycles = 13 + 2 * AC + 2 * displacement + 512 * displacement;
        AC = 0xFF;
        return cycles;
      }
      return kUndefinedCycles;
    case 0x90:
      return jump(opcode, true);
    case 0x94:
      return jump(opcode, (AC & 0x80) == 0);
    case 0x98:
      return jump(opcode, AC == 0);
    case 0x9C:
      return jump(opcode, AC != 0);
    case 0xA8:   // ILD
    case 0xB8: { // DLD
      const std::uint16_t address = effective_address(opcode);
      AC = static_cast<std::uint8_t>(link_.read(address) + ((opcode & 0x10) == 0 ? 1 : -1));
      link_.write(address, AC);
      return 22;
    }
    default:
      return kUndefinedCycles;
    }
  }

  int execute_one_byte(std::uint8_t opcode) {
    constexpr std::array<int, 8> kExtensionCycles = {6, 5, 6, 6, 6, 11, 7, 8};
    if (opcode >= 0x40) {
      const int operation = (opcode >> 3) & 7;
      if ((opcode & 7) != 0 || operation == 1) {
        return kUndefinedCycles;
      }
      operate(operation, E);
      return kExtensionCycles[static_cast<std::size_t>(operation)];
    }
    const std::size_t pointer = opcode & 3;
    switch (opcode) {
    case 0x00:
      link_.halt_pulse();
      return 8;
    case 0x01: { // XAE
      const std::uint8_t old = AC;
      AC = E;
      E = old;
      return 7;
    }
    case 0x02:
      SR &= static_cast<std::uint8_t>(~kCarry);
      return 5;
    case 0x03:
      SR |= kCarry;
      return 5;
    case 0x04:
      SR &= static_cast<std::uint8_t>(~kInterruptEnable);
      return 6;
    case 0x05: // IEN: the next instruction still runs first, which is how a handler gets away
      enable_delay_ = (SR & kInterruptEnable) == 0;
      SR |= kInterruptEnable;
      return 6;
    case 0x06: // CSA
      SR = static_cast<std::uint8_t>((SR & ~(kSenseA | kSenseB)) | (link_.sense_a() ? kSenseA : 0) |
                                     (link_.sense_b() ? kSenseB : 0));
      AC = SR;
      return 5;
    case 0x07: // CAS: the sense bits are the pins' and can't be written
      enable_delay_ = (SR & kInterruptEnable) == 0;
      SR = static_cast<std::uint8_t>((SR & (kSenseA | kSenseB)) | (AC & ~(kSenseA | kSenseB)));
      link_.flags_changed(SR & kFlags);
      return 6;
    case 0x08:
      return 5;
    case 0x19: // SIO
      link_.serial_out((E & 1) != 0);
      E = static_cast<std::uint8_t>((E >> 1) | (link_.serial_in() ? 0x80 : 0));
      return 5;
    case 0x1C: // SR
      AC >>= 1;
      return 5;
    case 0x1D: // SRL
      AC = static_cast<std::uint8_t>((AC >> 1) | (SR & kCarry));
      return 5;
    case 0x1E: // RR
      AC = static_cast<std::uint8_t>((AC >> 1) | (AC << 7));
      return 5;
    case 0x1F: { // RRL
      const bool out = (AC & 1) != 0;
      AC = static_cast<std::uint8_t>((AC >> 1) | (SR & kCarry));
      SR = static_cast<std::uint8_t>((SR & ~kCarry) | (out ? kCarry : 0));
      return 5;
    }
    case 0x30:
    case 0x31:
    case 0x32:
    case 0x33: { // XPAL
      const std::uint8_t old = AC;
      AC = static_cast<std::uint8_t>(P[pointer] & 0xFF);
      P[pointer] = static_cast<std::uint16_t>((P[pointer] & 0xFF00) | old);
      return 8;
    }
    case 0x34:
    case 0x35:
    case 0x36:
    case 0x37: { // XPAH
      const std::uint8_t old = AC;
      AC = static_cast<std::uint8_t>(P[pointer] >> 8);
      P[pointer] = static_cast<std::uint16_t>((P[pointer] & 0x00FF) | (old << 8));
      return 8;
    }
    case 0x3C:
    case 0x3D:
    case 0x3E:
    case 0x3F:
      exchange_program_counter(pointer);
      return 7;
    default:
      return kUndefinedCycles;
    }
  }

  static constexpr int kUndefinedCycles = 5;

  Link& link_;
  bool enable_delay_ = false;
};

} // namespace vitrine::devices
