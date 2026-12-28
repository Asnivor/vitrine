// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) Aaron Giles, Vas Crabb
// Derived from: MAME @ db241df3f0 src/devices/cpu/m6805/m6805.cpp, m68705.cpp, m68705.h (the times, the memory map, the
// timer), BSD-3-Clause Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/cpu/m6805/m6805_processor.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Motorola's MC6805R2 (and Thomson's EF6805R2), a microcontroller of 1980: 2K of ROM, 64 bytes of RAM, three ports of
// eight lines and a fourth that is read only, a timer, and a converter for four analogue voltages. Its time is in
// cycles, four of the clock's.
//
// Link is the board:
//   std::uint8_t mcu_port_in(int port);                           // the pins of port 0 to 3, A to D
//   void mcu_port_out(int port, std::uint8_t value, std::uint8_t driven);
//   std::uint8_t mcu_analogue(int channel);                       // of the supply's 255 parts
template <class Link>
class Mc6805r2 : public M6805Processor<Mc6805r2<Link>> {
  using Processor = M6805Processor<Mc6805r2>;
  friend Processor;

public:
  static constexpr std::size_t kRomSize = 0x1000; // from address 0, though the first 80h bytes aren't there
  static constexpr std::size_t kRamStart = 0x40;
  static constexpr std::size_t kRamSize = 0x40;
  static constexpr int kInterruptCycles = 11;

  Mc6805r2(Link& link, std::vector<std::uint8_t> rom) : link_(link), rom_(std::move(rom)) { rom_.resize(kRomSize); }

  void power_on() {
    ram_.fill(0);
    latches_.fill(0xff);
    pin_ = true;
    reset();
  }
  void reset() {
    directions_.fill(0);
    for (int port = 0; port < kPorts; ++port) {
      put_port(port);
    }
    requested_ = interrupted_ = false;
    prescaler_ = kPrescale - 1;
    timer_ = 0xff;
    timer_control_ = 0x7f;
    channel_ = 0;
    converted_ = 0;
    result_ = 0;
    this->reset_registers(kResetVector);
  }

  // The INT pin: its falling edge is remembered.
  void set_interrupt(bool level) {
    requested_ = requested_ || (pin_ && !level);
    pin_ = level;
  }

  // One instruction, or the taking of an interrupt; gives its cycles.
  int step() {
    interrupted_ = false;
    int cycles = kInterruptCycles;
    const bool timer_wants = (timer_control_ & (kTimerFlag | kTimerMask)) == kTimerFlag;
    if (!this->masked_ && (requested_ || timer_wants)) {
      this->take_interrupt(requested_ ? kPinVector : kTimerVector);
      requested_ = false;
      interrupted_ = true;
    } else {
      const std::uint8_t opcode = this->fetch();
      cycles = kCycles[opcode];
      this->execute(opcode);
    }
    pass(cycles);
    return cycles;
  }
  // The last step took an interrupt.
  [[nodiscard]] bool interrupted() const { return interrupted_; }

  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::uint8_t latch(int port) const { return latches_[static_cast<std::size_t>(port)]; }
  // Memory without any effect, for a debugger.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    address &= kAddressMask;
    if (address >= kRomStart) {
      return rom_[address];
    }
    return address >= kRamStart ? ram_[address - kRamStart] : std::uint8_t{0xff};
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("MC6805R2", 1, [&] {
      this->sync_registers(archive);
      archive.sync_array("RAM", std::span(ram_));
      archive.sync_array("Latches", std::span(latches_));
      archive.sync_array("Directions", std::span(directions_));
      archive.sync("Pin", pin_);
      archive.sync("Requested", requested_);
      archive.sync("Prescaler", prescaler_);
      archive.sync("Timer", timer_);
      archive.sync("TimerControl", timer_control_);
      archive.sync("Channel", channel_);
      archive.sync("Converted", converted_);
      archive.sync("Result", result_);
    });
    prescaler_ &= kPrescale - 1;
    converted_ = std::clamp(converted_, 0, kConversion);
  }

private:
  static constexpr bool kIsHc05 = false;
  static constexpr std::uint8_t kStackTop = 0x7f;
  static constexpr std::uint8_t kStackBottom = 0x60;
  static constexpr std::uint16_t kAddressMask = 0x0fff;
  static constexpr std::uint16_t kTimerVector = 0x0ff8;
  static constexpr std::uint16_t kPinVector = 0x0ffa;
  static constexpr std::uint16_t kSoftwareVector = 0x0ffc;
  static constexpr std::uint16_t kResetVector = 0x0ffe;

  static constexpr int kPorts = 3; // that have latches
  static constexpr std::uint16_t kRomStart = 0x80;
  // The registers.
  static constexpr std::uint16_t kPortD = 0x03;
  static constexpr std::uint16_t kDirections = 0x04;
  static constexpr std::uint16_t kTimer = 0x08;
  static constexpr std::uint16_t kTimerControl = 0x09;
  static constexpr std::uint16_t kConverterControl = 0x0e;
  static constexpr std::uint16_t kConverterResult = 0x0f;

  static constexpr std::uint8_t kTimerFlag = 0x80;
  static constexpr std::uint8_t kTimerMask = 0x40;
  static constexpr std::uint8_t kPrescalerClear = 0x08;
  static constexpr int kPrescale = 128; // by the mask, as in every known one
  static constexpr int kConversion = 30;

  // Those that are no instructions take 4.
  static constexpr std::array<std::uint8_t, 256> kCycles = {
      10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, // 0x: BRSET and BRCLR
      7,  7,  7,  7,  7,  7,  7,  7,  7,  7,  7,  7,  7,  7,  7,  7,  // 1x: BSET and BCLR
      4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  // 2x: the branches
      6,  4,  4,  6,  6,  4,  6,  6,  6,  6,  6,  4,  6,  6,  4,  6,  // 3x: read, change and write, direct
      4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  // 4x: A
      4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  // 5x: X
      7,  4,  4,  7,  7,  4,  7,  7,  7,  7,  7,  4,  7,  7,  4,  7,  // 6x: indexed with a byte
      6,  4,  4,  6,  6,  4,  6,  6,  6,  6,  6,  4,  6,  6,  4,  6,  // 7x: indexed
      9,  6,  4,  11, 4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  // 8x
      4,  4,  4,  4,  4,  4,  4,  2,  2,  2,  2,  2,  2,  2,  4,  2,  // 9x
      2,  2,  2,  2,  2,  2,  2,  4,  2,  2,  2,  2,  4,  8,  2,  4,  // Ax: immediate
      4,  4,  4,  4,  4,  4,  4,  5,  4,  4,  4,  4,  3,  7,  4,  5,  // Bx: direct
      5,  5,  5,  5,  5,  5,  5,  6,  5,  5,  5,  5,  4,  8,  5,  6,  // Cx: extended
      6,  6,  6,  6,  6,  6,  6,  7,  6,  6,  6,  6,  5,  9,  6,  7,  // Dx: indexed with a word
      5,  5,  5,  5,  5,  5,  5,  6,  5,  5,  5,  5,  4,  8,  5,  6,  // Ex: indexed with a byte
      4,  4,  4,  4,  4,  4,  4,  5,  4,  4,  4,  4,  3,  7,  4,  5,  // Fx: indexed
  };

  // ---- time ----
  void pass(int cycles) {
    prescaler_ += cycles; // the timer's pin, which can stop it, is high
    const int steps = prescaler_ / kPrescale;
    prescaler_ %= kPrescale;
    if (steps >= (timer_ != 0 ? timer_ : 0x100)) {
      timer_control_ |= kTimerFlag;
    }
    timer_ = static_cast<std::uint8_t>(timer_ - steps);
    // The converter begins again as soon as it has ended
    converted_ += cycles;
    if (converted_ >= kConversion) {
      converted_ = kConversion;
      result_ = channel_ < kChannels ? link_.mcu_analogue(channel_) : kReferences[channel_ - kChannels];
    }
  }

  // ---- memory ----
  [[nodiscard]] static constexpr std::uint16_t software_vector() { return kSoftwareVector; }
  [[nodiscard]] bool interrupt_pin() const { return pin_; }
  void put_port(int port) {
    link_.mcu_port_out(port, latches_[static_cast<std::size_t>(port)], directions_[static_cast<std::size_t>(port)]);
  }
  [[nodiscard]] std::uint8_t read(std::uint16_t address) {
    address &= kAddressMask;
    if (address < kPorts) {
      const std::uint8_t direction = directions_[address];
      const std::uint8_t pins = link_.mcu_port_in(address);
      return static_cast<std::uint8_t>((pins & ~direction) | (latches_[address] & direction));
    }
    switch (address) {
    case kPortD:
      return link_.mcu_port_in(kPortD);
    case kTimer:
      return timer_;
    case kTimerControl:
      return timer_control_ | 0x3f; // only its upper two bits are there
    case kConverterControl:
      return static_cast<std::uint8_t>((converted_ == kConversion ? 0x80 : 0) | 0x78 | channel_);
    case kConverterResult:
      return result_;
    default:
      return peek(address);
    }
  }
  void write(std::uint16_t address, std::uint8_t value) {
    address &= kAddressMask;
    if (address < kPorts) {
      latches_[address] = value;
      put_port(address);
    } else if (address >= kDirections && address < kDirections + kPorts) {
      directions_[address - kDirections] = value;
      put_port(address - kDirections);
    } else if (address == kTimer) {
      timer_ = value;
    } else if (address == kTimerControl) {
      if ((value & kPrescalerClear) != 0) {
        prescaler_ = 0;
      }
      timer_control_ = static_cast<std::uint8_t>((timer_control_ & value & kTimerFlag) | (value & kTimerMask));
    } else if (address == kConverterControl) {
      channel_ = value & 7;
      converted_ = 0;
    } else if (address >= kRamStart && address < kRamStart + kRamSize) {
      ram_[address - kRamStart] = value;
    }
  }

  static constexpr int kChannels = 4;
  static constexpr std::array<std::uint8_t, 4> kReferences = {0xff, 0x00, 0x40, 0x80}; // to test it with

  Link& link_;
  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, kPorts> latches_{};
  std::array<std::uint8_t, kPorts> directions_{};
  bool pin_ = true;
  bool requested_ = false;
  bool interrupted_ = false; // for a debugger: not in the state
  int prescaler_ = 0;
  std::uint8_t timer_ = 0xff;
  std::uint8_t timer_control_ = 0x7f;
  int channel_ = 0;
  int converted_ = 0; // the cycles since the converter began
  std::uint8_t result_ = 0;
};

} // namespace vitrine::devices
