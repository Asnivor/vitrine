// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/machine/e0516.cpp, e0516.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace vitrine::devices {

// The Microelectronic-Marin E050-16 clock and calendar, on three wires. See README.md.
class E0516 {
public:
  // `clock_hz` is the clock that run_to counts.
  // `output_select`: the level of the OUTSEL pin. Tied low, the chip lets a clock pass before a read's first bit.
  explicit E0516(std::int64_t clock_hz, bool output_select = true)
      : clock_hz_(clock_hz), output_select_(output_select) {}

  // Sets the date and time, "YYYY-MM-DD HH:MM:SS"; false if it isn't one.
  [[nodiscard]] bool start(std::string_view date_time);
  void run_to(std::int64_t now);

  void set_select(bool selected);
  void set_clock(bool level);
  void set_data(bool level) { data_in_ = level; }
  // The data wire as the chip leaves it: high while it isn't sending.
  [[nodiscard]] bool data() const { return !(selected_ && phase_ == Phase::Read) || data_out_; }

  void sync_state(emu::StateArchive& archive);

private:
  // The registers in the order of the chip's addresses, which is also that of reading them all.
  enum Register : std::size_t { kHour, kMinute, kDay, kMonth, kYear, kWeekday, kSecond, kRegisters };
  enum class Phase : std::uint8_t { Address, Read, Write };

  void clock_address();
  void clock_write();
  void count_second();

  std::int64_t clock_hz_;
  std::int64_t second_start_ = 0;
  std::array<std::uint8_t, kRegisters> registers_{}; // numbers, not BCD

  bool selected_ = false;
  bool clock_ = false;
  bool data_in_ = false;
  bool data_out_ = true;
  Phase phase_ = Phase::Address;
  bool output_select_ = true;
  bool waiting_ = false; // for the clock before the first bit
  int bits_ = 0; // so far in this phase
  std::uint8_t command_ = 0;
  std::uint8_t shift_ = 0;
};

} // namespace vitrine::devices
