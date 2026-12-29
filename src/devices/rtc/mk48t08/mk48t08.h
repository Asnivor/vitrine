// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// From the data sheet of the MK48T08 (Mostek, then SGS-Thomson).

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Mostek's MK48T08 "Timekeeper": 8K of RAM with a battery on top, whose last eight bytes are a clock. It counts the
// machine's seconds, so that a recording reads the same clock on every run.
class Mk48t08 {
public:
  static constexpr std::size_t kSize = 0x2000;

  // Sunday is day 1.
  void set_time(int year, int month, int day, int weekday, int hour, int minute, int second);
  // Every second.
  void tick();

  [[nodiscard]] std::uint8_t read(std::size_t address) const { return memory_[address & (kSize - 1)]; }
  void write(std::size_t address, std::uint8_t value);

  // The RAM without the clock.
  [[nodiscard]] std::span<std::uint8_t> kept() { return std::span(memory_).first(kClock); }
  [[nodiscard]] std::span<std::uint8_t, kSize> memory() { return memory_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kClock = kSize - 8;

  // As the registers have them, in decimal digits.
  enum Field : std::uint8_t { kSecond, kMinute, kHour, kWeekday, kDay, kMonth, kYear, kFields };

  bool count_up(Field field, unsigned last, unsigned first);
  [[nodiscard]] unsigned days() const;
  void show();

  std::array<std::uint8_t, kSize> memory_{};
  std::array<std::uint8_t, kFields> time_ = {0, 0, 0, 1, 1, 1, 0};
};

} // namespace vitrine::devices
