// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/sfc/coprocessor/epsonrtc/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Epson's RTC-4513: sixteen registers of four bits behind a serial port, which its cartridge turns into three
// addresses: the chip's choice, a digit, and whether it is ready.
class Rtc4513 {
public:
  static constexpr int kSpeed = 32'768 * 64;
  static constexpr std::size_t kKept = 16; // the registers, in the cartridge's battery

  // The registers have to stay where they are.
  explicit Rtc4513(std::span<std::uint8_t> registers) : registers_(registers) {}

  // From an empty battery it begins on the first of January 1995.
  void power_on();
  void run(int clocks);
  std::uint8_t read(unsigned address, std::uint8_t open);
  void write(unsigned address, std::uint8_t value);

  void sync_state(emu::StateArchive& archive);

private:
  enum class Mode : std::uint8_t { Command, Place, Read, Write };
  enum Register : std::uint8_t {
    kSecond,
    kSeconds, // tens, and that the battery was empty
    kMinute,
    kMinutes,
    kHour,
    kHours, // and that it is after noon
    kDay,
    kDays,
    kMonth,
    kMonths,
    kYear,
    kYears,
    kWeekday,
    kControl,    // held, the calendar goes, an alarm, round the seconds
    kAlarm,      // off, for a moment only, and its period
    kConditions, // seconds at nought, stopped, 24 hours, test
  };

  [[nodiscard]] bool on(Register number, unsigned bit) const { return (registers_[number] >> bit & 1) != 0; }
  void turn(Register number, unsigned bit, bool on);
  // The part of a register that is a digit.
  [[nodiscard]] unsigned digit(Register number, unsigned mask) const { return registers_[number] & mask; }
  void put(Register number, unsigned mask, unsigned value);

  std::uint8_t read_register(unsigned number);
  void write_register(unsigned number, std::uint8_t value);
  void busy();

  void step();
  void alarm(unsigned period);
  void tick();
  bool count_up(Register number);
  void next_second();
  void next_minute();
  void next_hour();
  void next_day();
  void next_month();
  void next_year();
  [[nodiscard]] bool is_last_day() const;

  std::span<std::uint8_t> registers_;
  std::uint32_t clock_ = 0;
  std::uint16_t seconds_ = 0; // of the hour
  std::uint8_t chosen_ = 0;
  Mode mode_ = Mode::Command;
  std::uint8_t digit_ = 0;
  std::uint8_t place_ = 0;
  std::uint8_t wait_ = 0;
  bool ready_ = false;
  bool changed_ = false; // the time, while it was read
  bool alarmed_ = false;
  bool held_back_ = false; // a second, while it was held
};

} // namespace vitrine::devices
