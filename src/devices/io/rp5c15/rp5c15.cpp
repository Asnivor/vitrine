// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/machine/rp5c15.cpp and rp5c15.h (the register model and alarm logic)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/io/rp5c15/rp5c15.h"

#include <cstdio>

namespace vitrine::devices {
namespace {
// The register write masks from MAME rp5c15.cpp: bank 0 (the clock) and bank 1 (the alarm).
constexpr std::uint8_t kWriteMask[2][16] = {
    {0x0F, 0x07, 0x0F, 0x07, 0x0F, 0x03, 0x07, 0x0F, 0x03, 0x0F, 0x01, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F},
    {0x03, 0x01, 0x0F, 0x07, 0x0F, 0x03, 0x07, 0x0F, 0x03, 0x00, 0x01, 0x03, 0x00, 0x0F, 0x0F, 0x0F}};
constexpr int kModeTimerEnable = 0x08;
constexpr int kModeAlarmEnable = 0x04;
constexpr int kResetAlarm = 0x01;
constexpr int kReset16Hz = 0x04;
constexpr int kReset1Hz = 0x08;
constexpr int kTicksPerSecond = 32768;
constexpr int k16HzTicks = kTicksPerSecond / 32;
constexpr int kOneHzTicks = kTicksPerSecond / 2;

int days_in_month(int month, int year) {
  static constexpr int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (month == 2 && year % 4 == 0) {
    return 29;
  }
  return month >= 1 && month <= 12 ? kDays[month - 1] : 0;
}

// Sakamoto's method; 0 = Sunday, as the RP5C15's day-of-week register counts.
int weekday_of(int year, int month, int day) {
  static constexpr int kOffset[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  int y = year;
  if (month < 3) {
    --y;
  }
  return (y + y / 4 - y / 100 + y / 400 + kOffset[(month - 1 + 12) % 12] + day) % 7;
}
} // namespace

void Rp5c15::reset() {
  time_.fill(0);
  alarm_regs_.fill(0);
  mode_ = reset_reg_ = 0;
  alarm_ = true;
  alarm_on_ = false;
  one_hz_ = sixteen_hz_ = false;
  sub_second_ = sub_one_ = 0;
  fraction_ = 0;
}

bool Rp5c15::start(std::string_view date_time) {
  int year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;
  char extra = '\0';
  const std::string text(date_time);
  if (std::sscanf(text.c_str(), "%d-%d-%d %d:%d:%d%c", &year, &month, &day, &hour, &minute, &second, &extra) != 6) {
    return false;
  }
  if (year < 0 || year > 9999 || month < 1 || month > 12 || day < 1 || day > days_in_month(month, year) || hour < 0 ||
      hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59) {
    return false;
  }
  reset();
  const int yy = year % 100;
  set_counter(kSecond, second);
  set_counter(kMinute, minute);
  set_counter(kHour, hour);
  time_[kWeekday] = static_cast<std::uint8_t>(weekday_of(year, month, day));
  set_counter(kDay, day);
  set_counter(kMonth, month);
  set_counter(kYear, yy);
  alarm_regs_[kYear] = static_cast<std::uint8_t>(yy % 4); // bank 1 register 12: leap-year count
  check_alarm();
  update_alarm_line();
  return true;
}

int Rp5c15::counter(int units) const {
  return static_cast<int>(time_[units]) + 10 * static_cast<int>(time_[units + 1]);
}

void Rp5c15::set_counter(int units, int value) {
  time_[units] = static_cast<std::uint8_t>(value % 10);
  time_[units + 1] = static_cast<std::uint8_t>(value / 10);
}

bool Rp5c15::time_valid() const {
  const int month = counter(kMonth);
  const int day = counter(kDay);
  const int year = counter(kYear);
  return month >= 1 && month <= 12 && day >= 1 && day <= days_in_month(month, year) && counter(kHour) <= 23 &&
         counter(kMinute) <= 59 && counter(kSecond) <= 59 && time_[kWeekday] <= 6;
}

void Rp5c15::increment_seconds() {
  int year = counter(kYear);
  int month = counter(kMonth);
  int day = counter(kDay);
  int weekday = time_[kWeekday] % 7;
  int hour = counter(kHour);
  int minute = counter(kMinute);
  int second = counter(kSecond);
  if (++second >= 60) {
    second = 0;
    if (++minute >= 60) {
      minute = 0;
      if (++hour >= 24) {
        hour = 0;
        weekday = (weekday + 1) % 7;
        if (++day > days_in_month(month, year)) {
          day = 1;
          if (++month > 12) {
            month = 1;
            year = (year + 1) % 100;
          }
        }
      }
    }
  }
  set_counter(kSecond, second);
  set_counter(kMinute, minute);
  set_counter(kHour, hour);
  time_[kWeekday] = static_cast<std::uint8_t>(weekday);
  set_counter(kDay, day);
  set_counter(kMonth, month);
  set_counter(kYear, year);
  alarm_regs_[kYear] = static_cast<std::uint8_t>(year % 4);
  check_alarm();
  update_alarm_line();
}

void Rp5c15::advance(std::int64_t cycles, int cycles_per_second) {
  if (cycles_per_second <= 0) {
    return;
  }
  fraction_ += cycles * kTicksPerSecond;
  while (fraction_ >= cycles_per_second) {
    fraction_ -= cycles_per_second;
    if (++sub_second_ >= k16HzTicks) {
      sub_second_ = 0;
      sixteen_hz_ = !sixteen_hz_;
      update_alarm_line();
    }
    if (++sub_one_ >= kOneHzTicks) {
      sub_one_ = 0;
      if (one_hz_ && (mode_ & kModeTimerEnable) != 0) {
        increment_seconds();
      }
      one_hz_ = !one_hz_;
      update_alarm_line();
    }
  }
}

std::uint8_t Rp5c15::read(int reg) const {
  reg &= 0x0F;
  switch (reg) {
  case kMode:
    return mode_;
  case kTest:
  case kReset:
    return 0; // write only
  default:
    return static_cast<std::uint8_t>((((mode_ & 1) != 0 ? alarm_regs_ : time_)[reg]) & 0x0F);
  }
}

void Rp5c15::write(int reg, std::uint8_t value) {
  value &= 0x0F;
  reg &= 0x0F;
  switch (reg) {
  case kMode:
    mode_ = value;
    update_alarm_line();
    return;
  case kTest:
    return; // test mode is not modelled (MAME ignores it too)
  case kReset:
    reset_reg_ = value;
    if ((value & kResetAlarm) != 0) {
      for (int i = kMinute; i < kMonth; ++i) {
        alarm_regs_[i] = 0;
      }
    }
    update_alarm_line();
    return;
  default:
    break;
  }
  if ((mode_ & 1) == 0) {
    // Bank 0: writing a clock digit re-validates the calendar and refreshes the leap-year register.
    time_[reg] = static_cast<std::uint8_t>(value & kWriteMask[0][reg]);
    if (time_valid()) {
      alarm_regs_[kYear] = static_cast<std::uint8_t>(counter(kYear) % 4);
      check_alarm();
    }
  } else if (reg == kAdjust) {
    // A write with bit 0 set adjusts the second (MAME's adjust_seconds); the host's clock is the emulated
    // time, so the six-bit divider restarts from the current second.
    sub_one_ = 0;
    alarm_regs_[reg] = static_cast<std::uint8_t>(value & kWriteMask[1][reg]);
  } else {
    alarm_regs_[reg] = static_cast<std::uint8_t>(value & kWriteMask[1][reg]);
    check_alarm();
  }
  update_alarm_line();
}

void Rp5c15::check_alarm() {
  // MAME rp5c15.cpp: registers from the minutes to the month (weekday included) compared against bank 1;
  // all zero in bank 1 re-arms a matching alarm once it has rung.
  bool all_match = true;
  bool all_zero = true;
  for (int i = kMinute; i < kMonth; ++i) {
    if (alarm_regs_[i] != 0) {
      all_zero = false;
    }
    if (alarm_regs_[i] != (time_[i] & kWriteMask[0][i])) {
      all_match = false;
    }
  }
  alarm_on_ = all_match || (!alarm_on_ && all_zero);
}

void Rp5c15::update_alarm_line() {
  // Active low: high unless the alarm is enabled and the selected 1 Hz / 16 Hz edge is present.
  const bool line = !(((mode_ & kModeAlarmEnable) != 0 && alarm_on_) &&
                      ((reset_reg_ & kReset16Hz) != 0 || sixteen_hz_) && ((reset_reg_ & kReset1Hz) != 0 || one_hz_));
  alarm_ = line;
}

void Rp5c15::sync_state(emu::StateArchive& archive) {
  archive.section("rp5c15", 1, [&] {
    archive.sync_array("time", std::span(time_));
    archive.sync_array("alarm_regs", std::span(alarm_regs_));
    archive.sync("mode", mode_);
    archive.sync("reset", reset_reg_);
    archive.sync("alarm", alarm_);
    archive.sync("alarm_on", alarm_on_);
    archive.sync("one_hz", one_hz_);
    archive.sync("sixteen_hz", sixteen_hz_);
    archive.sync("sub_second", sub_second_);
    archive.sync("sub_one", sub_one_);
    archive.sync("fraction", fraction_);
  });
}
} // namespace vitrine::devices
