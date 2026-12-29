// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/ws/cartridge/rtc.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/rtc/s3511/s3511.h"

#include <span>

namespace vitrine::devices {
namespace {

std::uint8_t bcd(int value) { return static_cast<std::uint8_t>(value / 10 * 16 + value % 10); }

// One more, and whether it is still below or at `most`; otherwise it is `first` again.
bool count(std::uint8_t& value, unsigned most, std::uint8_t first) {
  const unsigned next = (value & 0x0F) >= 9 ? (value & 0xF0U) + 0x10 : value + 1U;
  value = next <= most ? static_cast<std::uint8_t>(next) : first;
  return next <= most;
}

} // namespace

void S3511::power_on() {
  registers_.fill(0);
  registers_[kMonth] = registers_[kDay] = 1;
  registers_[kState] = kWasOff | kByFrequency;
  registers_[kAlarmMinute] = 0x80;
  command_ = index_ = 0;
  divider_ = 0;
  interrupt_ = false;
}

void S3511::set_time(int year, int month, int day, int weekday, int hour, int minute, int second) {
  registers_[kYear] = bcd(year % 100);
  registers_[kMonth] = bcd(month);
  registers_[kDay] = bcd(day);
  registers_[kWeekday] = bcd(weekday);
  registers_[kHour] = bcd(hour);
  registers_[kMinute] = bcd(minute);
  registers_[kSecond] = bcd(second);
  registers_[kState] = k24Hours;
}

// ---- its bytes ----

std::size_t S3511::length(unsigned command) {
  constexpr std::array<std::size_t, 8> kLengths = {0, 1, 7, 3, 2, 2, 0, 0};
  return kLengths[command >> 1 & 7];
}

void S3511::begin(unsigned command) {
  command_ = static_cast<std::uint8_t>(command & 15);
  index_ = 0;
  if (command_ >> 1 == kReset) {
    registers_.fill(0);
    registers_[kMonth] = registers_[kDay] = 1;
  }
}

std::size_t S3511::place() const {
  switch (command_ >> 1) {
  case kStatus:
    return kState;
  case kDateTime:
    return std::size_t{kYear} + index_;
  case kTime:
    return std::size_t{kHour} + index_;
  case kAlarm:
    return std::size_t{kAlarmHour} + index_;
  default:
    return kRegisters;
  }
}

std::uint8_t S3511::read_byte() {
  const std::size_t at = place();
  if (index_ >= length(command_) || at >= kRegisters) {
    return 0xFF;
  }
  ++index_;
  const std::uint8_t value = registers_[at];
  if (at == kState) {
    registers_[kState] &= static_cast<std::uint8_t>(~kWasOff);
  }
  return value;
}

void S3511::write_byte(std::uint8_t value) {
  const std::size_t at = place();
  if (index_ >= length(command_) || at >= kRegisters) {
    return;
  }
  ++index_;
  if (at == kState) {
    constexpr unsigned kWritable = k24Hours | kByAlarm | kByMinute | kByFrequency;
    registers_[at] = static_cast<std::uint8_t>((registers_[at] & ~kWritable) | (value & kWritable));
  } else {
    registers_[at] = at == kSecond ? value & 0x7F : value;
  }
}

// ---- time ----

void S3511::clock() {
  constexpr std::uint16_t kSecondIn = kClockHz;
  if (++divider_ == kSecondIn) {
    divider_ = 0;
    count_second();
  }
  check_interrupt();
}

void S3511::count_second() {
  if (count(registers_[kSecond], 0x59, 0) || count(registers_[kMinute], 0x59, 0)) {
    return;
  }
  const bool all_day = (registers_[kState] & k24Hours) != 0;
  constexpr std::uint8_t kAfternoon = 0x80;
  auto hour = static_cast<std::uint8_t>(registers_[kHour] & 0x3F);
  bool afternoon = (registers_[kHour] & kAfternoon) != 0;
  const bool same_half = count(hour, all_day ? 0x23 : 0x11, 0);
  if (!all_day && !same_half) {
    afternoon = !afternoon;
  }
  registers_[kHour] = static_cast<std::uint8_t>(hour | (afternoon ? kAfternoon : 0));
  if (same_half || (!all_day && afternoon)) {
    return;
  }
  count(registers_[kWeekday], 6, 0);
  constexpr std::array<std::uint8_t, 12> kDays = {0x31, 0x28, 0x31, 0x30, 0x31, 0x30,
                                                  0x31, 0x31, 0x30, 0x31, 0x30, 0x31};
  const unsigned month = (registers_[kMonth] >> 4) * 10U + (registers_[kMonth] & 15U);
  const unsigned year = (registers_[kYear] >> 4) * 10U + (registers_[kYear] & 15U);
  unsigned days = month >= 1 && month <= kDays.size() ? kDays[month - 1] : 0x31;
  if (month == 2 && year % 4 == 0) {
    ++days;
  }
  if (!count(registers_[kDay], days, 1) && !count(registers_[kMonth], 0x12, 1)) {
    count(registers_[kYear], 0x99, 0);
  }
}

// How its line goes by the clock is a guess in places, as it is in ares.
void S3511::check_interrupt() {
  const unsigned state = registers_[kState];
  if ((state & kByMinute) != 0) {
    constexpr std::uint16_t kPulse = 256;
    if (registers_[kSecond] == 0 && divider_ < kPulse) {
      interrupt_ = true;
    } else if ((state & kByFrequency) == 0 || registers_[kSecond] >= 0x30) {
      interrupt_ = false;
    }
  } else if ((state & kByFrequency) != 0) {
    const unsigned wave = ~(static_cast<unsigned>(divider_) << 1) & 0xFFFF;
    interrupt_ = (wave & (registers_[kAlarmHour] | static_cast<unsigned>(registers_[kAlarmMinute]) << 8)) != 0;
  } else if ((state & kByAlarm) != 0) {
    const unsigned mask = (state & k24Hours) != 0 ? 0x3F : 0xBF;
    interrupt_ = ((registers_[kHour] ^ registers_[kAlarmHour]) & mask) == 0 &&
                 ((registers_[kMinute] ^ registers_[kAlarmMinute]) & 0x7F) == 0;
  } else {
    interrupt_ = false;
  }
}

void S3511::sync_state(emu::StateArchive& archive) {
  archive.section("s3511", 1, [&] {
    archive.sync_array("registers", std::span(registers_));
    archive.sync("command", command_);
    archive.sync("index", index_);
    archive.sync("divider", divider_);
    archive.sync("interrupt", interrupt_);
  });
}

} // namespace vitrine::devices
