// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// From National Semiconductor's MM58274C data sheet.

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <string>

namespace vitrine::devices {

// National Semiconductor's MM58274C real-time clock: sixteen registers of four bits (README.md). It runs on the
// machine's time, so that a recording reads the same clock on every run.
class Mm58274 {
public:
  // `tick` is a tenth of a second in the caller's own units.
  explicit Mm58274(std::int64_t tick) : tick_(tick) {}

  // Sunday is day 1. The clock counts 24 hours from here on.
  void set_time(int year, int month, int day, int weekday, int hour, int minute);
  void run_to(std::int64_t time);

  [[nodiscard]] std::uint8_t peek(int index) const;
  // Reading the control register clears its two flags.
  [[nodiscard]] std::uint8_t read(int index);
  void write(int index, std::uint8_t value);
  // The interrupt pin.
  [[nodiscard]] bool interrupt() const { return interrupt_; }

  void sync_state(emu::StateArchive& archive, const std::string& name);

private:
  void next_minute();
  void next_hour();
  void next_day();
  void count_interrupt();

  std::int64_t tick_;
  std::int64_t time_ = 0;
  std::uint8_t control_ = 0;
  int tenths_ = 0;
  int second_ = 0;
  int minute_ = 0;
  int hour_ = 0; // as its digits show it
  bool afternoon_ = false;
  int day_ = 1;
  int month_ = 1;
  int year_ = 0; // of the century
  int weekday_ = 1;
  int since_leap_ = 0; // years
  bool twenty_four_ = true;
  std::uint8_t interrupt_control_ = 0;
  int interrupt_tenths_ = 0; // still to go
  bool changed_ = false;
  bool interrupt_ = false;
};

} // namespace vitrine::devices
