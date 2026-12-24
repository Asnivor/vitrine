// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/rtc/msm6242/msm6242.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace vitrine::devices {

// The Oki MSM5832: a real-time clock of thirteen 4-bit registers behind an address, a data bus and the lines HOLD, READ
// and WRITE, as a parallel port drives them (README.md). It runs on the machine's time, from a moment the machine sets,
// so a recording reads the same clock on every run.
class Msm5832 {
public:
  explicit Msm5832(std::uint32_t cycles_per_second) : clock_(cycles_per_second) {}

  // "YYYY-MM-DD HH:MM:SS", or false for anything else.
  bool start(std::string_view date_time);
  void advance(std::uint64_t cycles) { clock_.advance(cycles); }

  // The control lines and the address, together, as a port changes them.
  void set_lines(int address, bool hold, bool read, bool write);
  void set_data(std::uint8_t value) { data_ = static_cast<std::uint8_t>(value & 0x0F); }
  // What it puts on the data bus: nothing (all high) without READ.
  [[nodiscard]] std::uint8_t data() const;

  // A register's digit, whatever the lines say (tools and tests).
  [[nodiscard]] std::uint8_t digit(int reg) const;

  void sync_state(emu::StateArchive& archive, const std::string& name);

private:
  void store(int reg, std::uint8_t value);
  [[nodiscard]] bool leap_year() const;

  Msm6242 clock_; // the same calendar, with its registers in another order
  int address_ = 0;
  bool hold_ = false;
  bool read_ = false;
  bool write_ = false;
  bool twenty_four_ = true;
  std::uint8_t data_ = 0;
};

} // namespace vitrine::devices
