// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/m6805/m6805.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace vitrine::devices {

// Motorola's MC68705P3 microcontroller: the HMOS 6805, 112 bytes of RAM, its program in EPROM, 20 port lines and a
// timer. See README.md.
//
// The machine is a `Link`:
//   void mcu_cycles(int count);          // time passes, before what the instruction does is seen
//   std::uint8_t mcu_port_in(int port);  // the pins, for those that are inputs
//   void mcu_port_out(int port, std::uint8_t value, std::uint8_t direction);  // the latch, and which pins it drives
template <class Link>
class M68705p3 {
public:
  static constexpr int kPorts = 3;
  static constexpr std::size_t kRamStart = 0x10;
  static constexpr std::size_t kRomStart = 0x80;
  static constexpr std::size_t kRomSize = 0x800; // (what comes before kRomStart isn't used)

  M68705p3(Link& link, std::vector<std::uint8_t> rom) : link_(link), rom_(std::move(rom)) { rom_.resize(kRomSize); }

  void power_on() {
    ram_.fill(0);
    reset();
  }
  void reset() {
    cpu_.reset();
    latches_.fill(0xff);
    directions_.fill(0);
    timer_ = 0xff;
    prescaler_ = 0;
    timer_control_ = kTimerMasked;
    cpu_.start(kResetVector);
    for (int port = 0; port < kPorts; ++port) {
      put_port(port);
    }
  }

  // Runs one instruction, or takes an interrupt.
  void step() { cpu_.step(kSoftwareVector); }

  [[nodiscard]] const M6805<M68705p3, Hmos6805>& processor() const { return cpu_; }
  [[nodiscard]] std::span<const std::uint8_t> ram() const { return ram_; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("MC68705P3", 1, [&] {
      cpu_.sync_state(archive);
      archive.sync_array("RAM", std::span(ram_));
      archive.sync_array("Latches", std::span(latches_));
      archive.sync_array("Directions", std::span(directions_));
      archive.sync("Timer", timer_);
      archive.sync("Prescaler", prescaler_);
      archive.sync("TimerControl", timer_control_);
    });
  }

private:
  friend class M6805<M68705p3, Hmos6805>;

  enum Vector : std::uint16_t {
    kTimerVector = 0x7f8,
    kSoftwareVector = 0x7fc,
    kResetVector = 0x7fe,
  };
  static constexpr std::uint16_t kDirections = 4;
  static constexpr std::uint16_t kTimer = 8;
  static constexpr std::uint16_t kTimerControl = 9;
  static constexpr std::uint16_t kMaskOptions = 0x784;
  static constexpr std::uint8_t kTimerFlag = 0x80;
  static constexpr std::uint8_t kTimerMasked = 0x40;
  static constexpr std::uint8_t kClearPrescaler = 0x08;
  static constexpr std::uint8_t kOptionsRule = 0x40; // the options give the timer's divider

  [[nodiscard]] bool options_rule() const { return (rom_[kMaskOptions] & kOptionsRule) != 0; }

  void spend(int cycles) {
    link_.mcu_cycles(cycles);
    const int divider = (options_rule() ? rom_[kMaskOptions] : timer_control_) & 7;
    prescaler_ += static_cast<std::uint32_t>(cycles);
    const auto counts = static_cast<int>(prescaler_ >> divider);
    prescaler_ &= (1U << divider) - 1;
    // (from 0 it goes round to 255, 256 counts from the next flag)
    const int left = timer_ == 0 ? 256 : timer_;
    if (counts >= left) {
      timer_control_ |= kTimerFlag;
    }
    timer_ = static_cast<std::uint8_t>(timer_ - counts);
  }
  [[nodiscard]] std::uint16_t pending_vector() const {
    return (timer_control_ & (kTimerFlag | kTimerMasked)) == kTimerFlag ? std::uint16_t{kTimerVector}
                                                                        : std::uint16_t{0};
  }

  void put_port(int port) {
    link_.mcu_port_out(port, latches_[static_cast<std::size_t>(port)], directions_[static_cast<std::size_t>(port)]);
  }
  [[nodiscard]] std::uint8_t read(std::uint16_t address) {
    if (address >= kRomStart) {
      return rom_[address];
    }
    if (address >= kRamStart) {
      return ram_[address - kRamStart];
    }
    if (address < kPorts) {
      const std::uint8_t direction = directions_[address];
      const std::uint8_t pins = link_.mcu_port_in(address);
      const int value = (pins & ~direction) | (latches_[address] & direction);
      return static_cast<std::uint8_t>(address == 2 ? value | 0xf0 : value);
    }
    switch (address) {
    case kTimer: return timer_;
    case kTimerControl:
      return static_cast<std::uint8_t>(options_rule() ? timer_control_ | 0x3f : timer_control_ & ~kClearPrescaler);
    default: return 0xff;
    }
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (address >= kRomStart) {
      return;
    }
    if (address >= kRamStart) {
      ram_[address - kRamStart] = value;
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
    if (address == kTimer) {
      timer_ = value;
    } else if (address == kTimerControl) {
      timer_control_ = value;
      if (!options_rule() && (value & kClearPrescaler) != 0) {
        prescaler_ = 0;
      }
    }
  }

  Link& link_;
  M6805<M68705p3, Hmos6805> cpu_{*this};
  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, kRomStart - kRamStart> ram_{};
  std::array<std::uint8_t, kPorts> latches_{};
  std::array<std::uint8_t, kPorts> directions_{};
  std::uint8_t timer_ = 0;
  std::uint8_t timer_control_ = 0;
  std::uint32_t prescaler_ = 0; // in cycles
};

} // namespace vitrine::devices
