// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont
// Derived from: MAME src/devices/cpu/m6805/m68hc05e1.cpp (the MC68HC05E1's ports, timers and interrupts), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later (the processor itself is new)

#pragma once

#include "devices/cpu/m6805/m6805_processor.h"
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
class M68hc05 : public M6805Processor<M68hc05<Link>> {
  using Processor = M6805Processor<M68hc05>;
  friend Processor;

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
    latches_.fill(0);
    directions_.fill(0);
    pll_ = 0;
    timer_control_ = 0;
    one_second_ = 0;
    timer_count_ = 0;
    this->reset_registers(kResetVector);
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
        this->take_interrupt(vector);
        return;
      }
    }
    if (waiting_) {
      spend(kWaitCycles);
      return;
    }
    const std::uint8_t opcode = this->fetch();
    spend(kCycles[opcode]);
    this->execute(opcode);
  }

  // The one-second timer, which runs from the 32,768 Hz crystal.
  void tick_second() { one_second_ |= kSecondFlag; }

  [[nodiscard]] std::uint8_t direction(int port) const { return directions_[static_cast<std::size_t>(port)]; }
  [[nodiscard]] std::uint8_t latch(int port) const { return latches_[static_cast<std::size_t>(port)]; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::span<const std::uint8_t> ram() const { return ram_; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("M68HC05", 1, [&] {
      this->sync_registers(archive);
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

  // The processor's (M6805Processor)
  using Processor::masked_;
  using Processor::waiting_;
  static constexpr bool kIsHc05 = true;
  static constexpr std::uint8_t kStackTop = 0xff;
  static constexpr std::uint8_t kStackBottom = 0xc0;
  static constexpr std::uint16_t kAddressMask = 0x1fff;

  // Cycles for each opcode (Motorola's M68HC05 Applications Guide, appendix A). Those that aren't instructions take 2.
  static constexpr std::array<std::uint8_t, 256> kCycles = {
      5, 5, 5,  5,  5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, // 0x: BRSET and BRCLR
      5, 5, 5,  5,  5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, // 1x: BSET and BCLR
      3, 3, 3,  3,  3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, // 2x: the branches
      5, 2, 2,  5,  5, 2, 5, 5, 5, 5, 5, 2, 5, 4, 2, 5, // 3x: read, change and write, direct
      3, 2, 11, 3,  3, 2, 3, 3, 3, 3, 3, 2, 3, 3, 2, 3, // 4x: A
      3, 2, 2,  3,  3, 2, 3, 3, 3, 3, 3, 2, 3, 3, 2, 3, // 5x: X
      6, 2, 2,  6,  6, 2, 6, 6, 6, 6, 6, 2, 6, 5, 2, 6, // 6x: indexed with a byte
      5, 2, 2,  5,  5, 2, 5, 5, 5, 5, 5, 2, 5, 4, 2, 5, // 7x: indexed
      9, 6, 2,  10, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, // 8x
      2, 2, 2,  2,  2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, // 9x
      2, 2, 2,  2,  2, 2, 2, 2, 2, 2, 2, 2, 2, 6, 2, 2, // Ax: immediate
      3, 3, 3,  3,  3, 3, 3, 4, 3, 3, 3, 3, 2, 5, 3, 4, // Bx: direct
      4, 4, 4,  4,  4, 4, 4, 5, 4, 4, 4, 4, 3, 6, 4, 5, // Cx: extended
      5, 5, 5,  5,  5, 5, 5, 6, 5, 5, 5, 5, 4, 7, 5, 6, // Dx: indexed with a word
      4, 4, 4,  4,  4, 4, 4, 5, 4, 4, 4, 4, 3, 6, 4, 5, // Ex: indexed with a byte
      3, 3, 3,  3,  3, 3, 3, 4, 3, 3, 3, 3, 2, 5, 3, 4, // Fx: indexed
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

  [[nodiscard]] static bool interrupt_pin() { return true; } // nothing is connected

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
    case kPll:
      return pll_;
    case kTimerControl:
      return timer_control_;
    case kTimerCounter:
      return static_cast<std::uint8_t>(timer_count_ >> 2);
    case kOneSecond:
      return one_second_;
    default:
      return 0;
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
    case kOneSecond:
      one_second_ = value;
      break;
    default:
      break;
    }
  }
  Link& link_;
  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, kPorts> latches_{};
  std::array<std::uint8_t, kPorts> directions_{};
  std::uint8_t pll_ = 0;
  std::uint8_t timer_control_ = 0;
  std::uint8_t one_second_ = 0;
  std::uint32_t timer_count_ = 0; // in cycles
};

} // namespace vitrine::devices
