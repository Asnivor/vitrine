// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <string>

namespace vitrine::devices {

// The Oki MSM6242: a real-time clock of sixteen 4-bit registers (README.md), the SAM Coupé's SAMBUS clock. Registers
// 0-C are the time in BCD digits (seconds, minutes, hours, day, month, year, weekday); D, E and F control it (HOLD,
// 30-second adjust, REST, STOP, 24/12). It runs on the machine's time, from a fixed moment, so a recording reads the
// same clock on every run.
class Msm6242 {
public:
  explicit Msm6242(std::uint32_t cycles_per_second) : hz_(cycles_per_second) {}

  // The time (a two-digit year; the weekday 0-6, as the software counts it).
  void set_time(int year, int month, int day, int hour, int minute, int second, int weekday);
  // The machine's time passing.
  void advance(std::uint64_t cycles);

  [[nodiscard]] std::uint8_t read(int reg) const;  // (the low four bits)
  void write(int reg, std::uint8_t value);

  void sync_state(emu::StateArchive& ar, const std::string& name);

private:
  void carry();  // a second
  [[nodiscard]] bool twenty_four() const { return (cf_ & 0x04) != 0; }

  std::uint32_t hz_;
  std::uint64_t sub_ = 0;  // cycles into the second
  bool held_ = false;      // a second came while HOLD was set: it counts when HOLD is released
  int second_ = 0, minute_ = 0, hour_ = 0, day_ = 1, month_ = 1, year_ = 0, weekday_ = 0;  // hour_ 0-23
  std::uint8_t cd_ = 0, ce_ = 0, cf_ = 0x04;  // 24-hour mode
};

} // namespace vitrine::devices
