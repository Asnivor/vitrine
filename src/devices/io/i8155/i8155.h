// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder, AJR
// Derived from: MAME @ db241df3f0 src/devices/machine/i8155.cpp and i8155.h (the registers, and the timer's halves)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// Intel's 8155 (81C55): three ports and a 14-bit timer. Its 256 bytes of RAM are on the other side of the IO/M pin, which
// the machines here tie to I/O, so they are left out; so are the ports' strobed modes.
//
// Time is the timer's clock, in the caller's count. The timer's output is worked out from it when asked: high for the
// first half of the count and low for the second, or low for the last clock alone.
class I8155 {
public:
  enum Register : std::uint8_t { kCommand, kPortA, kPortB, kPortC, kTimerLow, kTimerHigh };
  struct Inputs {
    std::uint8_t a = 0xFF;
    std::uint8_t b = 0xFF;
    std::uint8_t c = 0xFF;
  };

  void reset(std::int64_t now);

  [[nodiscard]] std::uint8_t read(int reg, std::int64_t now, const Inputs& inputs);
  void write(int reg, std::uint8_t value, std::int64_t now);

  // The levels on a port: its latch, or as an input `undriven`, which is what the machine pulls it to.
  [[nodiscard]] std::uint8_t port_a(std::uint8_t undriven = 0xFF) const {
    return (command_ & kAOut) != 0 ? latches_[0] : undriven;
  }
  [[nodiscard]] std::uint8_t port_b(std::uint8_t undriven = 0xFF) const {
    return (command_ & kBOut) != 0 ? latches_[1] : undriven;
  }
  [[nodiscard]] std::uint8_t port_c(std::uint8_t undriven = 0xFF) const {
    return (command_ & kCMode) == kCOut ? latches_[2] : undriven;
  }

  void run_to(std::int64_t now);
  [[nodiscard]] bool timer_running() const { return running_; }
  // The TIMER OUT pin. The timer must have been run to `now`.
  [[nodiscard]] bool timer_output(std::int64_t now) const;
  // When the pin next changes, or INT64_MAX.
  [[nodiscard]] std::int64_t next_edge(std::int64_t now) const;
  // Clocks in one cycle of the output, once started.
  [[nodiscard]] int timer_period() const { return length_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint8_t kAOut = 0x01;
  static constexpr std::uint8_t kBOut = 0x02;
  static constexpr std::uint8_t kCMode = 0x0C;
  static constexpr std::uint8_t kCOut = 0x0C;

  void timer_command(int command, std::int64_t now);
  void load(std::int64_t now);
  [[nodiscard]] int first_half() const { return (length_ + 1) / 2; }
  [[nodiscard]] int count(std::int64_t now) const;

  std::array<std::uint8_t, 3> latches_{};
  std::uint8_t command_ = 0;
  std::uint16_t loaded_ = 0; // the length register: two bits of mode, and fourteen of length
  int length_ = 0;           // the count now running
  std::uint8_t mode_ = 0;
  bool running_ = false;
  bool stops_at_end_ = false;
  bool reload_ = false; // a start command came while it ran: the new count follows this one
  bool ended_ = false;  // the terminal count's flag in the status register
  std::int64_t started_ = 0;
};

} // namespace vitrine::devices
