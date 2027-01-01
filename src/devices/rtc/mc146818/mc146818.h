// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: b2 by Tom Seddon (github.com/tom-seddon/b2) @ 2cd8e53a8a, src/beeb/src/MC146818.cpp, GPL-3.0

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// The Motorola MC146818 real-time clock with 50 bytes of battery-backed RAM: the BBC Master's CMOS
// (its *CONFIGURE settings live there) and the PC AT's. The clock counts in BCD or binary (register B's DM bit), 12- or
// 24-hour, a second every million microseconds of the machine's time: deterministic, it starts from a
// fixed moment, not the host's clock.
class Mc146818 {
public:
  static constexpr int kRamSize = 50;

  Mc146818();

  // The RAM's contents (registers 14-63), as a machine's defaults or a saved battery.
  void set_ram(std::span<const std::uint8_t> data);
  [[nodiscard]] std::array<std::uint8_t, kRamSize> ram() const;

  void set_address(std::uint8_t value) { reg_ = static_cast<std::uint8_t>(value & 63); }
  [[nodiscard]] std::uint8_t address() const { return reg_; }
  [[nodiscard]] std::uint8_t peek() const { return regs_[reg_]; }
  std::uint8_t read();
  void write(std::uint8_t value);

  // One microsecond.
  void tick() { advance(1); }
  void advance(int microseconds);

  // The IRQ pin: a flag of register C is set and register B lets it out. Reading C clears them.
  [[nodiscard]] bool irq() const { return (regs_[kC] & 0x80) != 0; }

  // The clock's start (BCD or binary as register B says; 24-hour).
  void set_time(int year, int month, int day_of_month, int day_of_week, int hours, int minutes, int seconds);

  void sync_state(emu::StateArchive& ar);

private:
  enum : int { kSeconds = 0, kMinutes = 2, kHours = 4, kDayOfWeek = 6, kDayOfMonth = 7, kMonth = 8, kYear = 9,
               kA = 10, kB = 11, kC = 12, kD = 13, kRam = 14 };

  [[nodiscard]] bool binary() const { return (regs_[kB] & 0x04) != 0; }
  [[nodiscard]] bool hours24() const { return (regs_[kB] & 0x02) != 0; }
  [[nodiscard]] int get(int reg) const;
  void set(int reg, int value);
  void set_clamped(int reg, int value, int lo, int hi);
  bool inc(int reg, int max, int reset);  // true: it wrapped
  [[nodiscard]] int hours() const;
  void set_hours(int h);
  void crystal_tick();
  void count_second();
  [[nodiscard]] bool alarm_matches() const;
  void raise(std::uint8_t flags);

  std::array<std::uint8_t, 64> regs_{};
  std::uint8_t reg_ = 0;
  int crystal_ = 0;  // the 32,768 Hz crystal's cycles since the second began
  int fraction_ = 0; // of one of its cycles, in 1/1,000,000ths
};

} // namespace vitrine::devices
