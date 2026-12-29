// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/ws/cartridge/{rtc.cpp,cartridge.hpp}
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// Seiko's S-3511A, a calendar in BCD with an alarm and an interrupt line, by whole bytes: whoever has its three wires
// puts the bits together.
class S3511 {
public:
  static constexpr int kClockHz = 32'768;
  static constexpr std::size_t kRegisters = 10;

  // The upper three bits of its command byte's lower four; the lowest reads.
  enum Command : std::uint8_t { kReset = 0, kStatus = 1, kDateTime = 2, kTime = 3, kAlarm = 4, kTest = 5 };

  // From an empty battery.
  void power_on();
  // Years of the century, and 0 for Sunday; 24 hours.
  void set_time(int year, int month, int day, int weekday, int hour, int minute, int second);

  // How many bytes follow a command.
  [[nodiscard]] static std::size_t length(unsigned command);
  // Begins one. A reset is done at once.
  void begin(unsigned command);
  std::uint8_t read_byte();
  void write_byte(std::uint8_t value);

  // One of its 32,768 clocks a second.
  void clock();
  [[nodiscard]] bool interrupt() const { return interrupt_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum Register : std::uint8_t {
    kYear,
    kMonth,
    kDay,
    kWeekday,
    kHour,
    kMinute,
    kSecond,
    kState,
    kAlarmHour,
    kAlarmMinute
  };
  enum State : std::uint8_t { kByFrequency = 0x02, kByMinute = 0x08, kByAlarm = 0x20, k24Hours = 0x40, kWasOff = 0x80 };

  [[nodiscard]] std::size_t place() const;
  void count_second();
  void check_interrupt();

  std::array<std::uint8_t, kRegisters> registers_{};
  std::uint8_t command_ = 0;
  std::uint8_t index_ = 0;
  std::uint16_t divider_ = 0;
  bool interrupt_ = false;
};

} // namespace vitrine::devices
