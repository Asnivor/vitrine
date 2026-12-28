// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/machine/rp5c15.cpp and rp5c15.h (the register model and alarm logic)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <string_view>

namespace vitrine::devices {

// The Ricoh RP5C15 real-time clock of the Sharp MZ-2500: thirteen 4-bit clock registers (seconds to the
// tens of years in BCD), a second bank of thirteen alarm registers, the mode register (13), test (14) and
// reset (15). The mode register's bit 0 chooses which bank the CPU reads and writes.
//
// MAME rp5c15.cpp keeps its own calendar in the time bank and advances it by the RTC's 32.768 kHz clock
// divided down to the 16 Hz and 1 Hz square waves. Here the host passes emulated cycles (the machine's
// CPU clock); the divider and the calendar are in the state. The clock never reads the host's wall
// clock: start() sets a fixed date and time (the core's calendar sync setting).
//
// Not modelled (as in MAME): 12-hour mode, the test register, the timer reset, and the clock output
// pin's frequency selection (only its register is stored).
class Rp5c15 {
public:
  // "YYYY-MM-DD HH:MM:SS" (the year's last two digits). False, and the clock unchanged, if it isn't one.
  bool start(std::string_view date_time);
  void reset();

  // `cycles` of a clock running at `cycles_per_second` have passed.
  void advance(std::int64_t cycles, int cycles_per_second);

  // The CPU's register port: the low four bits of `reg` choose the register.
  [[nodiscard]] std::uint8_t read(int reg) const;
  void write(int reg, std::uint8_t value);

  // The /ALARM pin's level (active low: false when the alarm matches and the mode enables it).
  [[nodiscard]] bool alarm_line() const { return alarm_; }

  void sync_state(emu::StateArchive& archive);

private:
  // Register numbers, common to both banks (MAME's REGISTER_* enum).
  enum Register {
    kSecond = 0,
    kClockOutput = 0, // bank 1 register 0
    k10Second = 1,
    kAdjust = 1, // bank 1 register 1
    kMinute = 2,
    k10Minute = 3,
    kHour = 4,
    k10Hour = 5,
    kWeekday = 6,
    kDay = 7,
    k10Day = 8,
    kMonth = 9,
    k10Month = 10,
    kYear = 11,
    k10Year = 12,
    kMode = 13,
    kTest = 14,
    kReset = 15
  };

  [[nodiscard]] int counter(int units) const;
  void set_counter(int units, int value);
  void increment_seconds();
  void check_alarm();
  void update_alarm_line();
  [[nodiscard]] bool time_valid() const;

  std::array<std::uint8_t, 13> time_{};       // bank 0: the clock
  std::array<std::uint8_t, 13> alarm_regs_{}; // bank 1: the alarm and the clock-output select
  std::uint8_t mode_ = 0;
  std::uint8_t reset_reg_ = 0;
  bool alarm_ = true; // /ALARM pin: high (inactive)
  bool alarm_on_ = false;
  bool one_hz_ = false;
  bool sixteen_hz_ = false;
  int sub_second_ = 0;        // 32.768 kHz ticks toward the 16 Hz edge
  int sub_one_ = 0;           // 32.768 kHz ticks toward the 1 Hz edge
  std::int64_t fraction_ = 0; // cycles toward the next 32.768 kHz tick
};

} // namespace vitrine::devices
