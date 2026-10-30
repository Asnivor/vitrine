// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// From Oki's MSM6242B datasheet: the register map (S1-W, CD, CE, CF), BCD digits, HOLD and its held carry, the
// 30-second adjust, REST and STOP, 12- and 24-hour modes (PM in H10's bit 2), and the calendar's month lengths with
// a leap year every four.

#include "devices/rtc/msm6242/msm6242.h"

namespace vitrine::devices {

namespace {

int days_in(int month, int year) {
  static constexpr int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (month == 2 && year % 4 == 0) {
    return 29;
  }
  return month >= 1 && month <= 12 ? kDays[month - 1] : 31;
}

} // namespace

void Msm6242::set_time(int year, int month, int day, int hour, int minute, int second, int weekday) {
  year_ = year % 100;
  month_ = month;
  day_ = day;
  hour_ = hour;
  minute_ = minute;
  second_ = second;
  weekday_ = weekday % 7;
}

void Msm6242::advance(std::uint64_t cycles) {
  if ((cf_ & 0x03) != 0) {
    return;  // REST or STOP: the clock stands
  }
  sub_ += cycles;
  while (sub_ >= hz_) {
    sub_ -= hz_;
    if ((cd_ & 0x01) != 0) {
      held_ = true;  // HOLD: the carry waits
    } else {
      carry();
    }
  }
}

void Msm6242::carry() {
  if (++second_ < 60) {
    return;
  }
  second_ = 0;
  if (++minute_ < 60) {
    return;
  }
  minute_ = 0;
  if (++hour_ < 24) {
    return;
  }
  hour_ = 0;
  weekday_ = (weekday_ + 1) % 7;
  if (++day_ <= days_in(month_, year_)) {
    return;
  }
  day_ = 1;
  if (++month_ <= 12) {
    return;
  }
  month_ = 1;
  year_ = (year_ + 1) % 100;
}

std::uint8_t Msm6242::read(int reg) const {
  const int h12 = hour_ % 12 == 0 ? 12 : hour_ % 12;
  const int h = twenty_four() ? hour_ : h12;
  switch (reg & 0x0F) {
    case 0x0: return static_cast<std::uint8_t>(second_ % 10);
    case 0x1: return static_cast<std::uint8_t>(second_ / 10);
    case 0x2: return static_cast<std::uint8_t>(minute_ % 10);
    case 0x3: return static_cast<std::uint8_t>(minute_ / 10);
    case 0x4: return static_cast<std::uint8_t>(h % 10);
    case 0x5: return static_cast<std::uint8_t>(h / 10 | (!twenty_four() && hour_ >= 12 ? 0x04 : 0));
    case 0x6: return static_cast<std::uint8_t>(day_ % 10);
    case 0x7: return static_cast<std::uint8_t>(day_ / 10);
    case 0x8: return static_cast<std::uint8_t>(month_ % 10);
    case 0x9: return static_cast<std::uint8_t>(month_ / 10);
    case 0xA: return static_cast<std::uint8_t>(year_ % 10);
    case 0xB: return static_cast<std::uint8_t>(year_ / 10);
    case 0xC: return static_cast<std::uint8_t>(weekday_);
    case 0xD: return static_cast<std::uint8_t>(cd_ & 0x0D);  // (BUSY, bit 1, reads 0: the carry is instant)
    case 0xE: return ce_;
    default: return cf_;
  }
}

void Msm6242::write(int reg, std::uint8_t value) {
  value &= 0x0F;
  const auto units = [&](int& field) { field = field / 10 * 10 + value; };
  const auto tens = [&](int& field, int mask) { field = (value & mask) * 10 + field % 10; };
  switch (reg & 0x0F) {
    case 0x0: units(second_); break;
    case 0x1: tens(second_, 0x07); break;
    case 0x2: units(minute_); break;
    case 0x3: tens(minute_, 0x07); break;
    case 0x4:
    case 0x5:
      if (twenty_four()) {
        if ((reg & 0x0F) == 0x4) {
          units(hour_);
        } else {
          tens(hour_, 0x03);
        }
      } else {
        // 12-hour: the digits are 1-12, PM in H10's bit 2
        int h12 = hour_ % 12 == 0 ? 12 : hour_ % 12;
        bool pm = hour_ >= 12;
        if ((reg & 0x0F) == 0x4) {
          h12 = h12 / 10 * 10 + value;
        } else {
          h12 = (value & 0x01) * 10 + h12 % 10;
          pm = (value & 0x04) != 0;
        }
        hour_ = h12 % 12 + (pm ? 12 : 0);
      }
      break;
    case 0x6: units(day_); break;
    case 0x7: tens(day_, 0x03); break;
    case 0x8: units(month_); break;
    case 0x9: tens(month_, 0x01); break;
    case 0xA: units(year_); break;
    case 0xB: tens(year_, 0x0F); break;
    case 0xC: weekday_ = value & 0x07; break;
    case 0xD: {
      const bool was_held = (cd_ & 0x01) != 0;
      cd_ = static_cast<std::uint8_t>(value & 0x05);  // HOLD, IRQ flag (BUSY is read-only)
      if ((value & 0x08) != 0) {
        // 30-second adjust: to the nearest minute
        if (second_ >= 30) {
          second_ = 59;
          carry();
        } else {
          second_ = 0;
        }
        sub_ = 0;
      }
      if (was_held && (cd_ & 0x01) == 0 && held_) {
        held_ = false;
        carry();
      }
      break;
    }
    case 0xE: ce_ = value; break;
    default:
      // 24/12 changes only while REST is set (or set with it)
      if ((cf_ & 0x01) == 0 && (value & 0x01) == 0) {
        value = static_cast<std::uint8_t>((value & ~0x04) | (cf_ & 0x04));
      }
      cf_ = value;
      if ((cf_ & 0x01) != 0) {
        sub_ = 0;  // REST: the second starts again
      }
      break;
  }
}

void Msm6242::sync_state(emu::StateArchive& ar, const std::string& name) {
  ar.section(name, 1, [&] {
    ar.sync("sub", sub_);
    ar.sync("held", held_);
    ar.sync("second", second_);
    ar.sync("minute", minute_);
    ar.sync("hour", hour_);
    ar.sync("day", day_);
    ar.sync("month", month_);
    ar.sync("year", year_);
    ar.sync("weekday", weekday_);
    ar.sync("cd", cd_);
    ar.sync("ce", ce_);
    ar.sync("cf", cf_);
  });
}

} // namespace vitrine::devices
