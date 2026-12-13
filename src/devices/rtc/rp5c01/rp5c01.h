// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <string_view>

namespace vitrine::devices {

// The Ricoh RP5C01 real-time clock with its 26 nibbles of battery-backed RAM: the MSX2's clock, whose RAM holds
// the screen settings, the title and the password. Vitrine's own, written from the register layout in the MSX2
// Technical Handbook.
//
// Sixteen 4-bit registers in four blocks, selected by the mode register (13): block 0 the time (BCD digits: the
// seconds, minutes, hours, the day of the week, the day, month and year since 1980), block 1 the alarm and the
// 12/24-hour and leap-year registers, blocks 2 and 3 the RAM. Register 13 (the mode: the block, timer enable)
// and 14-15 (test, reset) are in every block.
//
// The clock never reads the host's time: it starts from a fixed date and time (a sync setting) and counts with
// the machine's emulated cycles, so a run repeats. The alarm output, the test register and 12-hour mode aren't
// modelled.
class Rp5c01 {
public:
  // Sets the time from "YYYY-MM-DD HH:MM:SS" (1980 to 2079). False, and the clock unchanged, if it isn't one.
  bool start(std::string_view date_time);
  // `cycles` of a clock running at `cycles_per_second` have passed.
  void advance(std::int64_t cycles, int cycles_per_second);

  // The ports: the register number, then its value (the low four bits).
  void select(std::uint8_t value) { selected_ = value & 15; }
  [[nodiscard]] std::uint8_t read() const;
  void write(std::uint8_t value);

  // The battery-backed RAM, blocks 2 and 3, for the machine to save and restore.
  [[nodiscard]] std::array<std::uint8_t, 26>& ram() { return ram_; }
  [[nodiscard]] const std::array<std::uint8_t, 26>& ram() const { return ram_; }

  void sync_state(emu::StateArchive& ar);

private:
  // Indices into the time and calendar digits (blocks 0 and 1): each value's units, its tens one above.
  static constexpr int kSeconds = 0;
  static constexpr int kMinutes = 2;
  static constexpr int kHours = 4;
  static constexpr int kWeekday = 6;
  static constexpr int kDay = 7;
  static constexpr int kMonth = 9;
  static constexpr int kYear = 11;
  static constexpr int kHourMode = 13 + 10; // block 1's register 10: 12/24 hours
  static constexpr int kLeapYear = 13 + 11; // block 1's register 11: years since a leap year

  void put_number(int index, int value);
  [[nodiscard]] int number(int index) const;
  // One added to a two-digit count that wraps at `limit`; true when it wrapped.
  bool count_up(int index, int limit);
  void tick_second();

  std::array<std::uint8_t, 26> digits_{}; // blocks 0 and 1
  std::array<std::uint8_t, 26> ram_{};    // blocks 2 and 3
  std::uint8_t selected_ = 0;
  std::uint8_t mode_ = 0x08; // register 13: bits 0-1 the block, bit 3 the timer enable
  std::int64_t cycles_ = 0;  // cycles toward the next second
};

} // namespace vitrine::devices
