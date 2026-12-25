// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// From TI's TMS9901 Programmable Systems Interface data manual.

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <string>

namespace vitrine::devices {

// Texas Instruments' TMS9901: fifteen interrupt pins with their masks, sixteen port pins, nine of them shared with
// interrupts 7 to 15, and an interval timer, in 32 bits of the TMS9900 family's serial I/O bus.
//
// Bit 0 chooses what bits 1 to 15 are: the interrupts, or the timer.
class Tms9901 {
public:
  static constexpr int kBits = 32;

  // `time` is in the clock's own cycles, here and below.
  void reset(std::int64_t time);

  // The level at a pin: interrupts 1 to 15, and ports 0 to 6. The other ports are pins of the interrupts'.
  void set_interrupt_pin(int number, bool high);
  void set_port_pin(int number, bool high);

  [[nodiscard]] bool read(int bit, std::int64_t time);
  void write(int bit, bool level, std::int64_t time);
  // The timer, which may ask for an interrupt.
  void advance(std::int64_t time);

  // Whether the interrupt request pin is asserted.
  [[nodiscard]] bool interrupt() const { return (requests() & masks_) != 0; }
  // What a port was last given, or `otherwise` while the pin is an input.
  [[nodiscard]] bool port(int number, bool otherwise) const {
    return (outputs_ >> number & 1) != 0 ? (levels_ >> number & 1) != 0 : otherwise;
  }

  void sync_state(emu::StateArchive& archive, const std::string& name);

private:
  static constexpr int kDivider = 64;
  static constexpr int kTimerInterrupt = 3;
  static constexpr int kFirstPort = 16;

  [[nodiscard]] unsigned requests() const;
  [[nodiscard]] bool port_pin(int number) const;

  std::uint16_t interrupt_pins_ = 0xFFFF; // a request is low
  std::uint16_t port_pins_ = 0xFFFF;
  std::uint16_t masks_ = 0;
  std::uint16_t outputs_ = 0; // the ports that have been written
  std::uint16_t levels_ = 0;
  bool clock_mode_ = false;
  bool timer_request_ = false;
  std::uint16_t interval_ = 0;
  std::uint16_t count_ = 0;
  std::uint16_t latched_ = 0; // the count as clock mode began
  std::int64_t tick_ = 0;
};

} // namespace vitrine::devices
