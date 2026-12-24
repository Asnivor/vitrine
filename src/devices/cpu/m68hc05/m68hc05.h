// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont
// Derived from: MAME src/devices/cpu/m6805/m68hc05e1.cpp (the MC68HC05E1's ports, timers and interrupts), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later (the processor itself is new)

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Motorola's MC68HC05E1 microcontroller: the HC05 processor, 368 bytes of RAM, 4 KB of ROM, three ports, a timer and a
// one-second interrupt. Apple's Egret is one. See README.md.
//
// The machine is a `Link`:
//   void mcu_cycles(int count);                       // time passes, before what the instruction does is seen
//   std::uint8_t mcu_port_in(int port);               // the pins, for those that are inputs
//   void mcu_port_out(int port, std::uint8_t value, std::uint8_t direction);  // the latch, and which pins it drives
template <class Link>
class M68hc05 {
public:
  static constexpr int kPorts = 3;
  static constexpr std::size_t kRamStart = 0x90;
  static constexpr std::size_t kRamSize = 0x170;
  static constexpr std::size_t kRomStart = 0x0f00;
  static constexpr std::size_t kRomSize = 0x1100;

  M68hc05(Link& link, std::vector<std::uint8_t> rom) : link_(link), rom_(std::move(rom)) { rom_.resize(kRomSize); }

  void power_on() {
    ram_.fill(0);
    reset();
  }
  void reset() {
    a_ = 0;
    x_ = 0;
    sp_ = kStackTop;
    half_ = negative_ = carry_ = false;
    zero_ = false;
    masked_ = true;
    waiting_ = false;
    latches_.fill(0);
    directions_.fill(0);
    pll_ = 0;
    timer_control_ = 0;
    one_second_ = 0;
    timer_count_ = 0;
    pc_ = read_vector(kResetVector);
    for (int port = 0; port < kPorts; ++port) {
      put_port(port);
    }
  }

  // Runs one instruction, or takes an interrupt, or lets a little time pass while the processor waits for one.
  void step() {
    constexpr int kWaitCycles = 2;
    constexpr int kInterruptCycles = 10;
    const std::uint16_t vector = pending_vector();
    if (vector != 0 && (waiting_ || !masked_)) {
      waiting_ = false;
      if (!masked_) {
        spend(kInterruptCycles);
        push_all();
        masked_ = true;
        pc_ = read_vector(vector);
        return;
      }
    }
    if (waiting_) {
      spend(kWaitCycles);
      return;
    }
    const std::uint8_t opcode = fetch();
    spend(kCycles[opcode]);
    execute(opcode);
  }

  // The one-second timer, which runs from the 32,768 Hz crystal.
  void tick_second() { one_second_ |= kSecondFlag; }

  [[nodiscard]] std::uint8_t direction(int port) const { return directions_[static_cast<std::size_t>(port)]; }
  [[nodiscard]] std::uint8_t latch(int port) const { return latches_[static_cast<std::size_t>(port)]; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::span<const std::uint8_t> ram() const { return ram_; }
  [[nodiscard]] std::uint16_t pc() const { return pc_; }
  [[nodiscard]] std::uint8_t a() const { return a_; }
  [[nodiscard]] std::uint8_t x() const { return x_; }
  [[nodiscard]] std::uint8_t sp() const { return sp_; }
  [[nodiscard]] std::uint8_t flags() const {
    return static_cast<std::uint8_t>(0xe0 | (half_ ? 0x10 : 0) | (masked_ ? 0x08 : 0) | (negative_ ? 0x04 : 0) |
                                     (zero_ ? 0x02 : 0) | (carry_ ? 0x01 : 0));
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("M68HC05", 1, [&] {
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
      archive.sync_array("RAM", std::span(ram_));
      archive.sync_array("Latches", std::span(latches_));
      archive.sync_array("Directions", std::span(directions_));
      archive.sync("PLL", pll_);
      archive.sync("TimerControl", timer_control_);
      archive.sync("OneSecond", one_second_);
      archive.sync("TimerCount", timer_count_);
    });
  }

private:
  enum Vector : std::uint16_t {
    kSecondVector = 0x1ff6,
    kTimerVector = 0x1ff8,
    kSoftwareVector = 0x1ffc,
    kResetVector = 0x1ffe,
  };
  // The registers.
  static constexpr std::uint16_t kDirections = 4;
  static constexpr std::uint16_t kPll = 7;
  static constexpr std::uint16_t kTimerControl = 8;
  static constexpr std::uint16_t kTimerCounter = 9;
  static constexpr std::uint16_t kOneSecond = 0x12;
  static constexpr std::uint8_t kTimerOverflow = 0x80;
  static constexpr std::uint8_t kRealTimeFlag = 0x40;
  static constexpr std::uint8_t kTimerEnable = 0x20;
  static constexpr std::uint8_t kSecondFlag = 0x40;
  static constexpr std::uint8_t kSecondEnable = 0x10;

  static constexpr std::uint8_t kStackTop = 0xff;
  static constexpr std::uint8_t kStackBottom = 0xc0;
  static constexpr std::uint16_t kAddressMask = 0x1fff;

  // Cycles for each opcode (Motorola's M68HC05 Applications Guide, appendix A). Those that aren't instructions take 2.
  static constexpr std::array<std::uint8_t, 256> kCycles = {
      5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, // 0x: BRSET and BRCLR
      5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, // 1x: BSET and BCLR
      3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, // 2x: the branches
      5, 2, 2, 5, 5, 2, 5, 5, 5, 5, 5, 2, 5, 4, 2, 5, // 3x: read, change and write, direct
      3, 2, 11, 3, 3, 2, 3, 3, 3, 3, 3, 2, 3, 3, 2, 3, // 4x: A
      3, 2, 2, 3, 3, 2, 3, 3, 3, 3, 3, 2, 3, 3, 2, 3, // 5x: X
      6, 2, 2, 6, 6, 2, 6, 6, 6, 6, 6, 2, 6, 5, 2, 6, // 6x: indexed with a byte
      5, 2, 2, 5, 5, 2, 5, 5, 5, 5, 5, 2, 5, 4, 2, 5, // 7x: indexed
      9, 6, 2, 10, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, // 8x
      2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, // 9x
      2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 6, 2, 2, // Ax: immediate
      3, 3, 3, 3, 3, 3, 3, 4, 3, 3, 3, 3, 2, 5, 3, 4, // Bx: direct
      4, 4, 4, 4, 4, 4, 4, 5, 4, 4, 4, 4, 3, 6, 4, 5, // Cx: extended
      5, 5, 5, 5, 5, 5, 5, 6, 5, 5, 5, 5, 4, 7, 5, 6, // Dx: indexed with a word
      4, 4, 4, 4, 4, 4, 4, 5, 4, 4, 4, 4, 3, 6, 4, 5, // Ex: indexed with a byte
      3, 3, 3, 3, 3, 3, 3, 4, 3, 3, 3, 3, 2, 5, 3, 4, // Fx: indexed
  };

  // ---- time ----

  // The timer overflows 1024 times slower than the clock that the PLL is set to: from 512 Hz to 4096.
  [[nodiscard]] std::uint32_t timer_period() const {
    constexpr std::uint32_t kFastest = 512; // in cycles
    return kFastest << (3 - (pll_ & 3));
  }
  void spend(int cycles) {
    link_.mcu_cycles(cycles);
    const std::uint32_t before = timer_count_;
    timer_count_ += static_cast<std::uint32_t>(cycles);
    if ((before ^ timer_count_) & timer_period()) {
      timer_control_ |= kTimerOverflow;
    }
  }
  [[nodiscard]] std::uint16_t pending_vector() const {
    if ((timer_control_ & (kTimerOverflow | kTimerEnable)) == (kTimerOverflow | kTimerEnable)) {
      return kTimerVector;
    }
    if ((one_second_ & (kSecondFlag | kSecondEnable)) == (kSecondFlag | kSecondEnable)) {
      return kSecondVector;
    }
    return 0;
  }

  // ---- memory ----

  void put_port(int port) {
    link_.mcu_port_out(port, latches_[static_cast<std::size_t>(port)], directions_[static_cast<std::size_t>(port)]);
  }
  [[nodiscard]] std::uint8_t read(std::uint16_t address) {
    address &= kAddressMask;
    if (address >= kRomStart) {
      return rom_[address - kRomStart];
    }
    if (address >= kRamStart) {
      return address < kRamStart + kRamSize ? ram_[address - kRamStart] : std::uint8_t{0};
    }
    if (address < kPorts) {
      const std::uint8_t direction = directions_[address];
      const std::uint8_t pins = link_.mcu_port_in(address);
      return static_cast<std::uint8_t>((pins & ~direction) | (latches_[address] & direction));
    }
    if (address >= kDirections && address < kDirections + kPorts) {
      return directions_[address - kDirections];
    }
    switch (address) {
    case kPll: return pll_;
    case kTimerControl: return timer_control_;
    case kTimerCounter: return static_cast<std::uint8_t>(timer_count_ >> 2);
    case kOneSecond: return one_second_;
    default: return 0;
    }
  }
  void write(std::uint16_t address, std::uint8_t value) {
    address &= kAddressMask;
    if (address >= kRamStart) {
      if (address < kRamStart + kRamSize) {
        ram_[address - kRamStart] = value;
      }
      return;
    }
    if (address < kPorts) {
      latches_[address] = value;
      put_port(address);
      return;
    }
    if (address >= kDirections && address < kDirections + kPorts) {
      directions_[address - kDirections] = value;
      put_port(address - kDirections);
      return;
    }
    switch (address) {
    case kPll:
      // Apple's programs ask for the third speed and are timed for the fourth (MAME's m68hc05e1.cpp).
      pll_ = (value & 3) == 2 ? static_cast<std::uint8_t>(value | 3) : value;
      break;
    case kTimerControl: {
      // A flag stays unless a zero is written to it.
      const int flags = timer_control_ & value & (kTimerOverflow | kRealTimeFlag);
      timer_control_ = static_cast<std::uint8_t>(flags | (value & ~(kTimerOverflow | kRealTimeFlag)));
      break;
    }
    case kOneSecond: one_second_ = value; break;
    default: break;
    }
  }
  [[nodiscard]] std::uint16_t read_vector(std::uint16_t address) {
    return static_cast<std::uint16_t>(((read(address) << 8) | read(address + 1)) & kAddressMask);
  }

  std::uint8_t fetch() { return read(pc_++); }
  std::uint16_t fetch_word() {
    const int high = fetch() << 8;
    return static_cast<std::uint16_t>(high | fetch());
  }

  void push(std::uint8_t value) {
    write(sp_, value);
    sp_ = sp_ == kStackBottom ? kStackTop : static_cast<std::uint8_t>(sp_ - 1);
  }
  std::uint8_t pull() {
    sp_ = sp_ == kStackTop ? kStackBottom : static_cast<std::uint8_t>(sp_ + 1);
    return read(sp_);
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
    case 0x0: branch_on_bit(operation); break;
    case 0x1: change_bit(operation); break;
    case 0x2: branch(operation); break;
    case 0x3: change_memory(operation, fetch()); break;
    case 0x4:
      if (operation == 2) {
        multiply();
      } else {
        change(operation, a_);
      }
      break;
    case 0x5: change(operation, x_); break;
    case 0x6: change_memory(operation, static_cast<std::uint16_t>(fetch() + x_)); break;
    case 0x7: change_memory(operation, x_); break;
    case 0x8: control(operation); break;
    case 0x9: inherent(operation); break;
    default: with_operand(group, operation); break;
    }
  }

  void branch_if(bool taken) {
    const auto offset = static_cast<std::int8_t>(fetch());
    if (taken) {
      pc_ = static_cast<std::uint16_t>(pc_ + offset);
    }
  }
  void branch_on_bit(int operation) {
    const std::uint8_t value = read(fetch());
    carry_ = ((value >> (operation >> 1)) & 1) != 0;
    branch_if(carry_ == ((operation & 1) == 0));
  }
  void change_bit(int operation) {
    const std::uint8_t address = fetch();
    const int bit = 1 << (operation >> 1);
    const int value = read(address);
    write(address, static_cast<std::uint8_t>((operation & 1) == 0 ? value | bit : value & ~bit));
  }
  void branch(int operation) {
    bool condition = true; // of the even one of each pair
    switch (operation >> 1) {
    case 1: condition = !carry_ && !zero_; break;
    case 2: condition = !carry_; break;
    case 3: condition = !zero_; break;
    case 4: condition = !half_; break;
    case 5: condition = !negative_; break;
    case 6: condition = !masked_; break;
    case 7: condition = false; break; // the interrupt pin, which is high
    default: break;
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
    case 0xa: value = set_nz(old - 1); break;
    case 0xc: value = set_nz(old + 1); break;
    case 0xd: set_nz(old); break;
    case 0xf: value = set_nz(0); break;
    default: break;
    }
  }
  void change_memory(int operation, std::uint16_t address) {
    constexpr int kTest = 0xd;
    std::uint8_t value = read(address);
    change(operation, value);
    if (operation != kTest) {
      write(address, value);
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
    case 0x1: pull_pc(); break; // RTS
    case 0x3:                   // SWI
      push_all();
      masked_ = true;
      pc_ = read_vector(kSoftwareVector);
      break;
    case 0xe: // STOP
    case 0xf: // WAIT
      masked_ = false;
      waiting_ = true;
      break;
    default: break;
    }
  }
  void inherent(int operation) {
    switch (operation) {
    case 0x7: x_ = a_; break;
    case 0x8: carry_ = false; break;
    case 0x9: carry_ = true; break;
    case 0xa: masked_ = false; break;
    case 0xb: masked_ = true; break;
    case 0xc: sp_ = kStackTop; break;
    case 0xf: a_ = x_; break;
    default: break;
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
    case 0xb: address = fetch(); break;
    case 0xc: address = fetch_word(); break;
    case 0xd: address = static_cast<std::uint16_t>(fetch_word() + x_); break;
    case 0xe: address = static_cast<std::uint16_t>(fetch() + x_); break;
    default: address = x_; break;
    }
    switch (operation) {
    case kStoreA: write(address, set_nz(a_)); break;
    case kStoreX: write(address, set_nz(x_)); break;
    case kCall:
      push_pc();
      pc_ = address;
      break;
    case kJump: pc_ = address; break;
    default: calculate(operation, read(address)); break;
    }
  }
  void calculate(int operation, std::uint8_t value) {
    switch (operation) {
    case 0x0: a_ = subtract(a_, value, 0); break;
    case 0x1: subtract(a_, value, 0); break;
    case 0x2: a_ = subtract(a_, value, carry_ ? 1 : 0); break;
    case 0x3: subtract(x_, value, 0); break;
    case 0x4: a_ = set_nz(a_ & value); break;
    case 0x5: set_nz(a_ & value); break;
    case 0x6: a_ = set_nz(value); break;
    case 0x8: a_ = set_nz(a_ ^ value); break;
    case 0x9: add(value, carry_ ? 1 : 0); break;
    case 0xa: a_ = set_nz(a_ | value); break;
    case 0xb: add(value, 0); break;
    case 0xe: x_ = set_nz(value); break;
    default: break;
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

  Link& link_;
  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, kPorts> latches_{};
  std::array<std::uint8_t, kPorts> directions_{};
  std::uint8_t a_ = 0;
  std::uint8_t x_ = 0;
  std::uint8_t sp_ = kStackTop;
  std::uint16_t pc_ = 0;
  bool half_ = false;
  bool masked_ = true;
  bool negative_ = false;
  bool zero_ = false;
  bool carry_ = false;
  bool waiting_ = false;
  std::uint8_t pll_ = 0;
  std::uint8_t timer_control_ = 0;
  std::uint8_t one_second_ = 0;
  std::uint32_t timer_count_ = 0; // in cycles
};

} // namespace vitrine::devices
