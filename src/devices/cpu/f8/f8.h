// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Juergen Buchmueller
// Derived from: MAME @ db241df3f0 src/devices/cpu/f8/f8.cpp, f8.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.
//   A C++ class template over the machine's bus (no virtual calls), with the instructions decoded by their fields and a
//   count of the clocks into each one, so that a machine can hold the CPU at an access.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace vitrine::devices {

// Fairchild's F8, as its CPU, the 3850, with the program counters and data counters that its memory chips keep copies
// of (a 3853 or 3852). It has no address bus: five control lines tell every chip what to do with its own counters, in
// short cycles of four clocks and long ones of six.
//
// Link is the machine's bus, called directly:
//
//   std::uint8_t read(std::uint16_t address);
//   void write(std::uint16_t address, std::uint8_t value);
//   std::uint8_t input(std::uint8_t port);
//   void output(std::uint8_t port, std::uint8_t value);
//   std::uint16_t interrupt_vector();              // acknowledges the interrupt
//   void instruction_start(std::uint16_t pc, bool interrupt);
template <class Link>
class F8 {
public:
  // The status register. The sign flag is set for a positive result.
  static constexpr std::uint8_t kPositive = 0x01;
  static constexpr std::uint8_t kCarry = 0x02;
  static constexpr std::uint8_t kZero = 0x04;
  static constexpr std::uint8_t kOverflow = 0x08;
  static constexpr std::uint8_t kInterrupts = 0x10;

  explicit F8(Link& link) : link_(link) {}

  std::uint8_t A = 0;
  std::uint8_t W = 0;
  std::uint8_t ISAR = 0;
  std::uint16_t PC0 = 0; // one past the instruction that has been fetched
  std::uint16_t PC1 = 0;
  std::uint16_t DC0 = 0;
  std::uint16_t DC1 = 0;
  std::array<std::uint8_t, 64> scratchpad{};

  // The scratchpad isn't cleared.
  void reset() {
    PC1 = PC0;
    PC0 = 0;
    W &= static_cast<std::uint8_t>(~kInterrupts);
    interrupted_ = false;
    clocks_ = kLong;
    fetch(kShort);
  }

  void set_interrupt(bool requested) { interrupt_request_ = requested; }

  // One instruction, with the interrupt that follows it and the fetch of the next. Returns the clocks it took.
  int step() {
    link_.instruction_start(pc(), interrupted_);
    interrupted_ = false;
    const std::uint8_t opcode = opcode_;
    execute(opcode);
    if (!holds_off_interrupts(opcode) && (W & kInterrupts) != 0 && interrupt_request_) {
      take_interrupt();
    }
    fetch(opcode >= 0x30 && opcode <= 0x3F ? kLong : kShort); // DS changes the scratchpad meanwhile
    return std::exchange(clocks_, 0);
  }

  [[nodiscard]] std::uint16_t pc() const { return static_cast<std::uint16_t>(PC0 - 1); }
  void set_pc(std::uint16_t address) {
    PC0 = static_cast<std::uint16_t>(address + 1);
    opcode_ = link_.read(address);
  }

  // During an access: the clocks since the step began, and how to make the CPU wait.
  [[nodiscard]] int elapsed() const { return clocks_; }
  void hold(int clocks) { clocks_ += clocks; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("F8", 1, [&] {
      archive.sync("A", A);
      archive.sync("W", W);
      archive.sync("ISAR", ISAR);
      archive.sync("PC0", PC0);
      archive.sync("PC1", PC1);
      archive.sync("DC0", DC0);
      archive.sync("DC1", DC1);
      archive.sync_array("scratchpad", std::span(scratchpad));
      archive.sync("opcode", opcode_);
      archive.sync("clocks", clocks_);
      archive.sync("interrupt_request", interrupt_request_);
      archive.sync("interrupted", interrupted_);
    });
  }

private:
  static constexpr int kShort = 4;
  static constexpr int kLong = 6;

  // The scratchpad's registers with names: J, and the halves of H, K and Q.
  static constexpr std::size_t kJ = 9;
  static constexpr std::size_t kH = 10;
  static constexpr std::size_t kK = 12;
  static constexpr std::size_t kQ = 14;

  static constexpr std::uint16_t high_byte(std::uint16_t word, std::uint8_t value) {
    return static_cast<std::uint16_t>((word & 0x00FF) | (value << 8));
  }
  static constexpr std::uint16_t low_byte(std::uint16_t word, std::uint8_t value) {
    return static_cast<std::uint16_t>((word & 0xFF00) | value);
  }
  static constexpr std::uint16_t moved(std::uint16_t word, std::uint8_t by) {
    return static_cast<std::uint16_t>(word + static_cast<std::int8_t>(by));
  }

  // After these the CPU doesn't look at the interrupt line: PK, EI, POP, LR W,J, OUT, PI, JMP and the long OUTS.
  static constexpr bool holds_off_interrupts(std::uint8_t opcode) {
    return opcode == 0x0C || (opcode >= 0x1B && opcode <= 0x1D) || (opcode >= 0x27 && opcode <= 0x29) ||
           (opcode >= 0xB4 && opcode <= 0xBF);
  }

  void fetch(int clocks) {
    opcode_ = link_.read(PC0++);
    clocks_ += clocks;
  }
  std::uint8_t operand(int clocks) {
    const std::uint8_t value = link_.read(PC0++);
    clocks_ += clocks;
    return value;
  }
  std::uint8_t load() {
    const std::uint8_t value = link_.read(DC0++);
    clocks_ += kLong;
    return value;
  }

  void take_interrupt() {
    clocks_ += 2 * kLong;
    const std::uint16_t vector = link_.interrupt_vector();
    PC1 = PC0;
    PC0 = vector;
    clocks_ += 2 * kLong;
    W &= static_cast<std::uint8_t>(~kInterrupts);
    // the opcode after the interrupted instruction was never fetched, so PC1 is where to go back to
    interrupted_ = true;
  }

  // ---- arithmetic ----
  void set_flags(std::uint8_t result, int others = 0) {
    W = static_cast<std::uint8_t>((W & kInterrupts) | others | (result == 0 ? kZero : 0) |
                                  ((result & 0x80) == 0 ? kPositive : 0));
  }
  static int add_flags(int left, int right, int sum) {
    return (sum > 0xFF ? kCarry : 0) | (((left ^ sum) & (right ^ sum) & 0x80) != 0 ? kOverflow : 0);
  }
  std::uint8_t add(std::uint8_t left, std::uint8_t right, int carry = 0) {
    const int sum = left + right + carry;
    const auto result = static_cast<std::uint8_t>(sum);
    set_flags(result, add_flags(left, right, sum));
    return result;
  }
  // The program has added 66h to one of the numbers; the flags are the binary sum's, and a digit that gave no carry has
  // its six taken off again.
  std::uint8_t add_decimal(std::uint8_t left, std::uint8_t right) {
    const std::uint8_t sum = add(left, right);
    const bool carry = left + right > 0xFF;
    const bool half_carry = (left & 0x0F) + (right & 0x0F) > 0x0F;
    const int high = (sum & 0xF0) + (carry ? 0 : 0xA0);
    const int low = (sum & 0x0F) + (half_carry ? 0 : 0x0A);
    return static_cast<std::uint8_t>((high & 0xF0) | (low & 0x0F));
  }
  void compare(std::uint8_t value) { add(static_cast<std::uint8_t>(~A), value, 1); }
  void logic(int result) {
    A = static_cast<std::uint8_t>(result);
    set_flags(A);
  }

  // ---- the scratchpad ----
  // The register an instruction's low four bits name: 0 to 11, or the one ISAR points to. ISAR's low digit then moves
  // on or back by one, within its eight.
  std::size_t pick(int field) {
    if (field < 12) {
      return static_cast<std::size_t>(field);
    }
    const std::size_t index = ISAR;
    if (field != 12) {
      ISAR = static_cast<std::uint8_t>((ISAR & 0x38) | ((ISAR + (field == 13 ? 1 : 7)) & 0x07));
    }
    return index;
  }

  void branch(bool taken) {
    if (taken) {
      const std::uint8_t distance = link_.read(PC0);
      PC0 = moved(PC0, distance);
      clocks_ += kLong;
    } else {
      operand(kShort);
    }
  }

  void execute(std::uint8_t opcode) {
    const int field = opcode & 0x0F;
    switch (opcode >> 4) {
    case 0x0:
    case 0x1:
    case 0x2:
      execute_special(opcode);
      break;
    case 0x3: // DS
      if (field != 15) {
        std::uint8_t& value = scratchpad[pick(field)];
        value = add(value, 0xFF);
      }
      break;
    case 0x4: // LR A,r
      if (field != 15) {
        A = scratchpad[pick(field)];
      }
      break;
    case 0x5: // LR r,A
      if (field != 15) {
        scratchpad[pick(field)] = A;
      }
      break;
    case 0x6: // LISU, LISL
      ISAR = static_cast<std::uint8_t>(field < 8 ? (ISAR & 0x07) | (field << 3) : (ISAR & 0x38) | (field & 0x07));
      break;
    case 0x7: // LIS
      A = static_cast<std::uint8_t>(field);
      break;
    case 0x8:
      execute_memory(field);
      break;
    case 0x9: // BF
      clocks_ += kShort;
      branch((W & field) == 0);
      break;
    case 0xA: // INS
      if (field < 2) {
        clocks_ += kShort;
        logic(link_.input(static_cast<std::uint8_t>(field)));
      } else if (field > 3) {
        clocks_ += kLong;
        logic(link_.input(static_cast<std::uint8_t>(field)));
        clocks_ += kLong;
      }
      break;
    case 0xB: // OUTS
      if (field < 2) {
        clocks_ += kShort;
        link_.output(static_cast<std::uint8_t>(field), A);
      } else if (field > 3) {
        clocks_ += kLong;
        link_.output(static_cast<std::uint8_t>(field), A);
        clocks_ += kLong;
      }
      break;
    case 0xC: // AS
      if (field != 15) {
        A = add(A, scratchpad[pick(field)]);
      }
      break;
    case 0xD: // ASD
      if (field != 15) {
        clocks_ += kShort;
        A = add_decimal(A, scratchpad[pick(field)]);
      }
      break;
    case 0xE: // XS
      if (field != 15) {
        logic(A ^ scratchpad[pick(field)]);
      }
      break;
    default: // NS
      if (field != 15) {
        logic(A & scratchpad[pick(field)]);
      }
      break;
    }
  }

  // 00h to 2Fh.
  void execute_special(std::uint8_t opcode) {
    switch (opcode) {
    case 0x00: // LR A,KU to LR A,QL
    case 0x01:
    case 0x02:
    case 0x03:
      A = scratchpad[kK + opcode];
      break;
    case 0x04: // LR KU,A to LR QL,A
    case 0x05:
    case 0x06:
    case 0x07:
      scratchpad[kK + opcode - 4] = A;
      break;
    case 0x08: // LR K,P
      store_word(kK, PC1);
      break;
    case 0x09: // LR P,K
      PC1 = load_word(kK);
      break;
    case 0x0A: // LR A,IS
      A = ISAR;
      break;
    case 0x0B: // LR IS,A
      ISAR = static_cast<std::uint8_t>(A & 0x3F);
      break;
    case 0x0C: // PK
      PC1 = PC0;
      PC0 = load_word(kK);
      break;
    case 0x0D: // LR P0,Q
      PC0 = load_word(kQ);
      break;
    case 0x0E: // LR Q,DC
      store_word(kQ, DC0);
      break;
    case 0x0F: // LR DC,Q
      DC0 = load_word(kQ);
      break;
    case 0x10: // LR DC,H
      DC0 = load_word(kH);
      break;
    case 0x11: // LR H,DC
      store_word(kH, DC0);
      break;
    case 0x12: // SR 1
      logic(A >> 1);
      break;
    case 0x13: // SL 1
      logic(A << 1);
      break;
    case 0x14: // SR 4
      logic(A >> 4);
      break;
    case 0x15: // SL 4
      logic(A << 4);
      break;
    case 0x16: // LM
      A = load();
      break;
    case 0x17: // ST
      link_.write(DC0++, A);
      clocks_ += kLong;
      break;
    case 0x18: // COM
      logic(~A);
      break;
    case 0x19: // LNK
      A = add(A, 0, (W & kCarry) != 0 ? 1 : 0);
      break;
    case 0x1A: // DI
      clocks_ += kShort;
      W &= static_cast<std::uint8_t>(~kInterrupts);
      break;
    case 0x1B: // EI
      clocks_ += kShort;
      W |= kInterrupts;
      break;
    case 0x1C: // POP
      PC0 = PC1;
      clocks_ += kShort;
      break;
    case 0x1D: // LR W,J
      clocks_ += kShort;
      W = static_cast<std::uint8_t>(scratchpad[kJ] & 0x1F);
      break;
    case 0x1E: // LR J,W
      scratchpad[kJ] = W;
      break;
    case 0x1F: // INC
      A = add(A, 1);
      break;
    case 0x20: // LI
      A = operand(kLong);
      break;
    case 0x21: // NI
      logic(A & operand(kLong));
      break;
    case 0x22: // OI
      logic(A | operand(kLong));
      break;
    case 0x23: // XI
      logic(A ^ operand(kLong));
      break;
    case 0x24: // AI
      A = add(A, operand(kLong));
      break;
    case 0x25: // CI
      compare(operand(kLong));
      break;
    case 0x26: { // IN
      const std::uint8_t port = operand(kLong);
      logic(link_.input(port));
      clocks_ += kLong;
      break;
    }
    case 0x27: { // OUT
      const std::uint8_t port = operand(kLong);
      link_.output(port, A);
      clocks_ += kLong;
      break;
    }
    case 0x28: // PI
      A = operand(kLong);
      PC1 = static_cast<std::uint16_t>(PC0 + 1);
      clocks_ += kShort;
      jump_to_page(A);
      break;
    case 0x29: // JMP
      A = operand(kLong);
      jump_to_page(A);
      break;
    case 0x2A: // DCI
      DC0 = high_byte(DC0, link_.read(PC0++));
      clocks_ += kLong + kShort;
      DC0 = low_byte(DC0, link_.read(PC0++));
      clocks_ += kLong + kShort;
      break;
    case 0x2C: // XDC
      std::swap(DC0, DC1);
      clocks_ += kShort;
      break;
    default: // 2B is NOP; the others do nothing either
      break;
    }
  }

  // 80h to 8Fh.
  void execute_memory(int field) {
    switch (field) {
    case 0x8: // AM
      A = add(A, load());
      break;
    case 0x9: // AMD
      A = add_decimal(A, load());
      break;
    case 0xA: // NM
      logic(A & load());
      break;
    case 0xB: // OM
      logic(A | load());
      break;
    case 0xC: // XM
      logic(A ^ load());
      break;
    case 0xD: // CM
      compare(load());
      break;
    case 0xE: // ADC
      DC0 = moved(DC0, A);
      clocks_ += kLong;
      break;
    case 0xF: // BR7
      branch((ISAR & 7) != 7);
      break;
    default: // BT
      clocks_ += kShort;
      branch((W & field) != 0);
      break;
    }
  }

  void jump_to_page(std::uint8_t page) {
    PC0 = low_byte(PC0, link_.read(PC0));
    clocks_ += kLong;
    PC0 = high_byte(PC0, page);
    clocks_ += kLong;
  }
  void store_word(std::size_t at, std::uint16_t word) {
    scratchpad[at] = static_cast<std::uint8_t>(word >> 8);
    scratchpad[at + 1] = static_cast<std::uint8_t>(word);
    clocks_ += 2 * kLong;
  }
  std::uint16_t load_word(std::size_t at) {
    clocks_ += 2 * kLong;
    return static_cast<std::uint16_t>((scratchpad[at] << 8) | scratchpad[at + 1]);
  }

  Link& link_;
  std::uint8_t opcode_ = 0x2B;
  int clocks_ = 0;
  bool interrupt_request_ = false;
  bool interrupted_ = false;
};

} // namespace vitrine::devices
