// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder,Sven Schnelle
// Derived from: MAME @ db241df3f0 src/devices/machine/msm58321.cpp and msm58321.h (the register model)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <string_view>

namespace vitrine::devices {

// OKI's MSM58321 real-time clock (the FM Towns): thirteen 4-bit BCD registers from seconds to tens of years, a reset of its
// divider, and reference signals. Time is its crystal's 32,768 Hz, counted by the machine and never the host's clock:
// start() sets the date. The machine works the strobes: write_address(), write() and read() are what they do.
class Msm58321 {
public:
  // "YYYY-MM-DD HH:MM:SS". False, and the clock unchanged, if it isn't one.
  bool start(std::string_view date_time);
  void run_to(std::int64_t clock);

  void write_address(std::uint8_t value) { address_ = value & 15; }
  void write(std::uint8_t value);
  [[nodiscard]] std::uint8_t read() const;
  // The BUSY pin: from 244 us before the digits change until 427 us after it.
  [[nodiscard]] bool busy() const;

  void sync_state(emu::StateArchive& archive);

private:
  enum Register {
    kSecond = 0,
    k10Second,
    kMinute,
    k10Minute,
    kHour,
    k10Hour,
    kWeekday,
    kDay,
    k10Day,
    kMonth,
    k10Month,
    kYear,
    k10Year,
    kReset,
    kReference
  };

  [[nodiscard]] int pair(int units) const;
  void set_pair(int units, int value);
  [[nodiscard]] int hour24() const;
  void set_hour24(int hour);
  [[nodiscard]] int days_in_month() const;
  void next_second();

  std::array<std::uint8_t, 13> digits_{0, 0, 0, 0, 0, 0, 6, 1, 0, 1, 0, 0, 0};
  std::uint8_t address_ = 15;
  int divider_ = 0; // crystal clocks since the last second
  std::int64_t clock_ = 0;
};

} // namespace vitrine::devices
