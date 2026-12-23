// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) R. Belmont
// Derived from: MAME src/devices/machine/mm58167.cpp and .h (BSD-3-Clause)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace vitrine::devices {

// National Semiconductor's MM58167 (README.md): a clock that counts from thousandths of a second to months in BCD, as
// many bytes of memory that it compares with them, and interrupts. It knows no year. It runs on the machine's time from
// a moment it is given, so a recording reads the same clock on every run.
class Mm58167 {
public:
  explicit Mm58167(double cycles_per_second) : cycles_per_millisecond_(cycles_per_second / 1000.0) {}

  // "YYYY-MM-DD HH:MM:SS". False, and nothing changed, for anything else.
  bool start(std::string_view date_and_time);
  // The machine's time passing.
  void advance(int cycles);

  // The 32 registers. Reading the interrupt status clears it.
  std::uint8_t read(int reg);
  [[nodiscard]] std::uint8_t peek(int reg) const;
  void write(int reg, std::uint8_t value);
  [[nodiscard]] bool irq() const { return status_ != 0; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kCounters = 8;

  void millisecond();
  void second();
  void compare();
  [[nodiscard]] std::uint8_t counter(std::size_t index) const;
  void request(int source);

  double cycles_per_millisecond_;
  std::int64_t cycles_ = 0;       // since the clock was started
  std::int64_t milliseconds_ = 0; // and how many were counted in them
  int thousandths_ = 0;
  int second_ = 0;
  int minute_ = 0;
  int hour_ = 0;
  int weekday_ = 1; // 1 to 7, Sunday first
  int day_ = 1;
  int month_ = 1;
  std::array<std::uint8_t, kCounters> latches_{}; // the memory it compares with
  std::uint8_t status_ = 0;
  std::uint8_t enabled_ = 0;
  bool equal_ = false;
};

} // namespace vitrine::devices
