// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (C) Curt Coder
//
// Derived from: MAME src/mame/epson/px8_m.cpp (GPL-2.0-or-later), its uPD7508: the commands, status bits and key codes.

// The uPD7508 of Epson's PX-8 and PX-4, a 4-bit processor that is always on: it scans the keyboard, keeps the clock,
// measures the batteries and switches the power. Its program was never dumped, so this does what its commands are described to do.

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

namespace vitrine::cores {

class EpsonSubCpu {
public:
  enum class Model : std::uint8_t { PX8, PX4 }; // the PX-4's has other meanings for a few of the commands

  EpsonSubCpu(Model model, int clock_hz) : model_(model), clock_hz_(clock_hz) {
    keys_.reserve(kKeyRoom);
    reply_.reserve(kReplyRoom);
    command_.reserve(kReplyRoom);
  }

  // The batteries in: the clock at "YYYY-MM-DD HH:MM:SS". False if that isn't a date.
  bool power_on(std::string_view date_time);
  // The main processor starts. `woken`: by the power switch, with its memory as it was.
  void main_reset(bool woken);

  // The switches in the capsules' compartment: the country, and whether there is a RAM disk.
  void set_switches(std::uint8_t value) { switches_ = value; }

  // Often: counts the time, and looks at the keyboard a hundred times a second, when it returns true.
  bool run_to(std::int64_t now, const MatrixKeyboard& keyboard);
  // The power switch was put to off.
  void switch_off();

  // A byte from the main processor, and the one it gets back. It is `value` itself if there is no other.
  [[nodiscard]] std::uint8_t exchange(std::uint8_t value);

  [[nodiscard]] bool interrupt() const { return interrupt_; }
  // The main processor asked for its power to be cut, once.
  [[nodiscard]] bool take_power_off() {
    const bool asked = power_off_;
    power_off_ = false;
    return asked;
  }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kKeyRoom = 7;
  static constexpr std::size_t kReplyRoom = 16;
  static constexpr int kRows = 9;
  static constexpr std::uint8_t kNoKey = 0xFF;

  struct Clock {
    std::uint8_t year = 0, month = 1, day = 1, hour = 0, minute = 0, second = 0, weekday = 0;
  };

  void start_keyboard();
  void execute();
  [[nodiscard]] std::size_t length_of(std::uint8_t command) const;
  void read_status();
  void set_clock();
  void read_clock();
  void raise_status(std::uint8_t bits);
  void key(std::uint8_t code);
  void scan(std::int64_t now, const MatrixKeyboard& keyboard);
  void count_second();
  void count_minute();

  const Model model_;
  const int clock_hz_;
  std::uint8_t switches_ = 0;
  std::vector<std::uint8_t> command_;
  std::vector<std::uint8_t> reply_; // the next byte first
  std::vector<std::uint8_t> keys_;  // codes that wait
  std::array<std::uint8_t, kRows> down_{};
  std::uint8_t status_ = 0;
  bool interrupt_ = false;
  bool switched_on_ = true;
  bool power_off_ = false;

  std::uint8_t repeat_code_ = kNoKey;
  std::int64_t repeat_time_ = 0;
  std::uint8_t repeat_delay_ = 0;    // 1/64 s
  std::uint8_t repeat_interval_ = 0; // 1/256 s
  bool repeats_ = true;
  bool key_interrupts_ = true;
  bool one_key_ = false; // the PX-4's: room for one key only
  bool second_interrupts_ = false;
  bool alarm_interrupts_ = false;

  Clock clock_;
  std::array<std::uint8_t, 6> alarm_{};
  std::int64_t next_scan_ = 0;
  std::int64_t next_second_ = 0;
};

} // namespace vitrine::cores
