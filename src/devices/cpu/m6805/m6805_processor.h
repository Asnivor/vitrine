// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// The processor that Motorola's 6805 and 68HC05 microcontrollers have in common: its registers and its instructions,
// but not their times. Machine is the microcontroller, which derives from this, makes it a friend and gives
//
//   static constexpr bool kIsHc05;                      // with MUL, WAIT and STOP
//   static constexpr std::uint8_t kStackTop, kStackBottom;
//   static constexpr std::uint16_t kAddressMask;
//   std::uint8_t read(std::uint16_t address);
//   void write(std::uint16_t address, std::uint8_t value);
//   std::uint16_t software_vector();                    // SWI's
//   bool interrupt_pin();                               // for BIL and BIH
//
// An opcode that is no instruction does nothing.
template <class Machine>
class M6805Processor {
public:
  [[nodiscard]] std::uint16_t pc() const { return pc_; }
  [[nodiscard]] std::uint8_t a() const { return a_; }
  [[nodiscard]] std::uint8_t x() const { return x_; }
  [[nodiscard]] std::uint8_t sp() const { return sp_; }
  [[nodiscard]] std::uint8_t flags() const {
    return static_cast<std::uint8_t>(0xe0 | (half_ ? 0x10 : 0) | (masked_ ? 0x08 : 0) | (negative_ ? 0x04 : 0) |
                                     (zero_ ? 0x02 : 0) | (carry_ ? 0x01 : 0));
  }
  // For a debugger.
  void set_pc(std::uint16_t value) { pc_ = value & Machine::kAddressMask; }
  void set_a(std::uint8_t value) { a_ = value; }
  void set_x(std::uint8_t value) { x_ = value; }

protected:
  M6805Processor() = default;

  void reset_registers(std::uint16_t reset_vector) {
    a_ = 0;
    x_ = 0;
    sp_ = Machine::kStackTop;
    half_ = negative_ = carry_ = zero_ = false;
    masked_ = true;
    waiting_ = false;
    pc_ = read_vector(reset_vector);
  }
  void take_interrupt(std::uint16_t vector) {
    push_all();
    masked_ = true;
    pc_ = read_vector(vector);
  }
  void sync_registers(emu::StateArchive& archive) {
    archive.sync("A", a_);
    archive.sync("X", x_);
    archive.sync("SP", sp_);
    archive.sync("PC", pc_);
    archive.sync("Half", half_);
    archive.sync("Masked", masked_);
    archive.sync("Negative", negative_);
    archive.sync("Zero", zero_);
    archive.sync("Carry", carry_);
    archive.sync("Waiting", waiting_);
  }

  [[nodiscard]] Machine& machine() { return static_cast<Machine&>(*this); }
  [[nodiscard]] std::uint16_t read_vector(std::uint16_t address) {
    const int high = machine().read(address) << 8;
    return static_cast<std::uint16_t>((high | machine().read(static_cast<std::uint16_t>(address + 1))) &
                                      Machine::kAddressMask);
  }

  std::uint8_t fetch() { return machine().read(pc_++); }
  std::uint16_t fetch_word() {
    const int high = fetch() << 8;
    return static_cast<std::uint16_t>(high | fetch());
  }

  void push(std::uint8_t value) {
    machine().write(sp_, value);
    sp_ = sp_ == Machine::kStackBottom ? Machine::kStackTop : static_cast<std::uint8_t>(sp_ - 1);
  }
  std::uint8_t pull() {
    sp_ = sp_ == Machine::kStackTop ? Machine::kStackBottom : static_cast<std::uint8_t>(sp_ + 1);
    return machine().read(sp_);
  }
  void push_pc() {
    push(static_cast<std::uint8_t>(pc_));
    push(static_cast<std::uint8_t>(pc_ >> 8));
  }
  void pull_pc() {
    const int high = pull() << 8;
    pc_ = static_cast<std::uint16_t>(high | pull());
  }
  void push_all() {
    push_pc();
    push(x_);
    push(a_);
    push(flags());
  }

  // ---- instructions ----

  std::uint8_t set_nz(int value) {
    const auto result = static_cast<std::uint8_t>(value);
    negative_ = (result & 0x80) != 0;
    zero_ = result == 0;
    return result;
  }

  void execute(std::uint8_t opcode) {
    const int group = opcode >> 4;
    const int operation = opcode & 15;
    switch (group) {
    case 0x0:
      branch_on_bit(operation);
      break;
    case 0x1:
      change_bit(operation);
      break;
    case 0x2:
      branch(operation);
      break;
    case 0x3:
      change_memory(operation, fetch());
      break;
    case 0x4:
      if (operation == 2) {
        if constexpr (Machine::kIsHc05) {
          multiply();
        }
      } else {
        change(operation, a_);
      }
      break;
    case 0x5:
      change(operation, x_);
      break;
    case 0x6:
      change_memory(operation, static_cast<std::uint16_t>(fetch() + x_));
      break;
    case 0x7:
      change_memory(operation, x_);
      break;
    case 0x8:
      control(operation);
      break;
    case 0x9:
      inherent(operation);
      break;
    default:
      with_operand(group, operation);
      break;
    }
  }

  void branch_if(bool taken) {
    const auto offset = static_cast<std::int8_t>(fetch());
    if (taken) {
      pc_ = static_cast<std::uint16_t>(pc_ + offset);
    }
  }
  void branch_on_bit(int operation) {
    const std::uint8_t value = machine().read(fetch());
    carry_ = ((value >> (operation >> 1)) & 1) != 0;
    branch_if(carry_ == ((operation & 1) == 0));
  }
  void change_bit(int operation) {
    const std::uint8_t address = fetch();
    const int bit = 1 << (operation >> 1);
    const int value = machine().read(address);
    machine().write(address, static_cast<std::uint8_t>((operation & 1) == 0 ? value | bit : value & ~bit));
  }
  void branch(int operation) {
    bool condition = true; // of the even one of each pair
    switch (operation >> 1) {
    case 1:
      condition = !carry_ && !zero_;
      break;
    case 2:
      condition = !carry_;
      break;
    case 3:
      condition = !zero_;
      break;
    case 4:
      condition = !half_;
      break;
    case 5:
      condition = !negative_;
      break;
    case 6:
      condition = !masked_;
      break;
    case 7:
      condition = !machine().interrupt_pin();
      break;
    default:
      break;
    }
    branch_if(condition == ((operation & 1) == 0));
  }

  void change(int operation, std::uint8_t& value) {
    const int old = value;
    switch (operation) {
    case 0x0: // NEG
      value = set_nz(-old);
      carry_ = value != 0;
      break;
    case 0x3: // COM
      value = set_nz(~old);
      carry_ = true;
      break;
    case 0x4: // LSR
      value = set_nz(old >> 1);
      carry_ = (old & 1) != 0;
      break;
    case 0x6: // ROR
      value = set_nz((old >> 1) | (carry_ ? 0x80 : 0));
      carry_ = (old & 1) != 0;
      break;
    case 0x7: // ASR
      value = set_nz((old >> 1) | (old & 0x80));
      carry_ = (old & 1) != 0;
      break;
    case 0x8: // LSL
      value = set_nz(old << 1);
      carry_ = (old & 0x80) != 0;
      break;
    case 0x9: // ROL
      value = set_nz((old << 1) | (carry_ ? 1 : 0));
      carry_ = (old & 0x80) != 0;
      break;
    case 0xa:
      value = set_nz(old - 1);
      break;
    case 0xc:
      value = set_nz(old + 1);
      break;
    case 0xd:
      set_nz(old);
      break;
    case 0xf:
      value = set_nz(0);
      break;
    default:
      break;
    }
  }
  void change_memory(int operation, std::uint16_t address) {
    constexpr int kTest = 0xd;
    std::uint8_t value = machine().read(address);
    change(operation, value);
    if (operation != kTest) {
      machine().write(address, value);
    }
  }
  void multiply() {
    const int product = x_ * a_;
    x_ = static_cast<std::uint8_t>(product >> 8);
    a_ = static_cast<std::uint8_t>(product);
    half_ = false;
    carry_ = false;
  }

  void control(int operation) {
    switch (operation) {
    case 0x0: { // RTI
      const int flags = pull();
      half_ = (flags & 0x10) != 0;
      masked_ = (flags & 0x08) != 0;
      negative_ = (flags & 0x04) != 0;
      zero_ = (flags & 0x02) != 0;
      carry_ = (flags & 0x01) != 0;
      a_ = pull();
      x_ = pull();
      pull_pc();
      break;
    }
    case 0x1:
      pull_pc();
      break;  // RTS
    case 0x3: // SWI
      push_all();
      masked_ = true;
      pc_ = read_vector(machine().software_vector());
      break;
    case 0xe: // STOP
    case 0xf: // WAIT
      if constexpr (Machine::kIsHc05) {
        masked_ = false;
        waiting_ = true;
      }
      break;
    default:
      break;
    }
  }
  void inherent(int operation) {
    switch (operation) {
    case 0x7:
      x_ = a_;
      break;
    case 0x8:
      carry_ = false;
      break;
    case 0x9:
      carry_ = true;
      break;
    case 0xa:
      masked_ = false;
      break;
    case 0xb:
      masked_ = true;
      break;
    case 0xc:
      sp_ = Machine::kStackTop;
      break;
    case 0xf:
      a_ = x_;
      break;
    default:
      break;
    }
  }

  void with_operand(int group, int operation) {
    constexpr int kStoreA = 0x7;
    constexpr int kJump = 0xc;
    constexpr int kCall = 0xd;
    constexpr int kStoreX = 0xf;
    std::uint16_t address = 0;
    switch (group) {
    case 0xa:
      if (operation == kCall) { // BSR
        const auto offset = static_cast<std::int8_t>(fetch());
        push_pc();
        pc_ = static_cast<std::uint16_t>(pc_ + offset);
        return;
      }
      address = pc_++;
      break;
    case 0xb:
      address = fetch();
      break;
    case 0xc:
      address = fetch_word();
      break;
    case 0xd:
      address = static_cast<std::uint16_t>(fetch_word() + x_);
      break;
    case 0xe:
      address = static_cast<std::uint16_t>(fetch() + x_);
      break;
    default:
      address = x_;
      break;
    }
    switch (operation) {
    case kStoreA:
      machine().write(address, set_nz(a_));
      break;
    case kStoreX:
      machine().write(address, set_nz(x_));
      break;
    case kCall:
      push_pc();
      pc_ = address;
      break;
    case kJump:
      pc_ = address;
      break;
    default:
      calculate(operation, machine().read(address));
      break;
    }
  }
  void calculate(int operation, std::uint8_t value) {
    switch (operation) {
    case 0x0:
      a_ = subtract(a_, value, 0);
      break;
    case 0x1:
      subtract(a_, value, 0);
      break;
    case 0x2:
      a_ = subtract(a_, value, carry_ ? 1 : 0);
      break;
    case 0x3:
      subtract(x_, value, 0);
      break;
    case 0x4:
      a_ = set_nz(a_ & value);
      break;
    case 0x5:
      set_nz(a_ & value);
      break;
    case 0x6:
      a_ = set_nz(value);
      break;
    case 0x8:
      a_ = set_nz(a_ ^ value);
      break;
    case 0x9:
      add(value, carry_ ? 1 : 0);
      break;
    case 0xa:
      a_ = set_nz(a_ | value);
      break;
    case 0xb:
      add(value, 0);
      break;
    case 0xe:
      x_ = set_nz(value);
      break;
    default:
      break;
    }
  }
  std::uint8_t subtract(int from, int value, int borrow) {
    const int result = from - value - borrow;
    carry_ = result < 0;
    return set_nz(result);
  }
  void add(int value, int carry) {
    const int result = a_ + value + carry;
    half_ = (a_ & 15) + (value & 15) + carry > 15;
    carry_ = result > 0xff;
    a_ = set_nz(result);
  }

  std::uint8_t a_ = 0;
  std::uint8_t x_ = 0;
  std::uint8_t sp_ = 0xff;
  std::uint16_t pc_ = 0;
  bool half_ = false;
  bool masked_ = true;
  bool negative_ = false;
  bool zero_ = false;
  bool carry_ = false;
  bool waiting_ = false;
};

} // namespace vitrine::devices
