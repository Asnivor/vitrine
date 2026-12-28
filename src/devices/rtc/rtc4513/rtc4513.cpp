// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/sfc/coprocessor/epsonrtc/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/rtc/rtc4513/rtc4513.h"

#include <algorithm>
#include <array>
#include <utility>

namespace vitrine::devices {

void Rtc4513::power_on() {
  if (std::ranges::all_of(registers_, [](std::uint8_t digit) { return digit == 0; })) {
    constexpr std::array<std::uint8_t, kKept> kStart = {0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 5, 9, 0, 2, 0, 4};
    std::ranges::copy(kStart, registers_.begin());
  }
  clock_ = 0;
  seconds_ = 0;
  chosen_ = 0;
  mode_ = Mode::Command;
  digit_ = place_ = wait_ = 0;
  ready_ = changed_ = alarmed_ = held_back_ = false;
}

void Rtc4513::turn(Register number, unsigned bit, bool on) {
  registers_[number] = static_cast<std::uint8_t>((registers_[number] & ~(1U << bit)) | (on ? 1U << bit : 0U));
}
void Rtc4513::put(Register number, unsigned mask, unsigned value) {
  registers_[number] = static_cast<std::uint8_t>((registers_[number] & ~mask) | (value & mask));
}

// ---- time ----

void Rtc4513::run(int clocks) {
  constexpr std::uint32_t kStep = 256; // 125 microseconds
  if (wait_ != 0) {
    wait_ = static_cast<std::uint8_t>(std::max(wait_ - clocks, 0));
    ready_ = ready_ || wait_ == 0;
  }
  while (clocks > 0) {
    const int part = std::min(clocks, static_cast<int>(kStep - clock_ % kStep));
    clocks -= part;
    clock_ += static_cast<std::uint32_t>(part);
    if (clock_ % kStep == 0) {
      step();
    }
  }
}

void Rtc4513::step() {
  constexpr std::uint32_t kDuty = kSpeed / 128;
  constexpr std::uint32_t kShortest = kSpeed / 64;
  if (on(kControl, 3)) { // to the nearest minute
    turn(kControl, 3, false);
    if (digit(kSeconds, 7) >= 3) {
      next_minute();
    }
    put(kSecond, 15, 0);
    put(kSeconds, 7, 0);
  }
  if (clock_ % kDuty == 0 && on(kAlarm, 1)) {
    alarmed_ = false;
  }
  if (clock_ % kShortest == 0) {
    alarm(0);
  }
  if (clock_ < static_cast<std::uint32_t>(kSpeed)) {
    return;
  }
  constexpr unsigned kMinuteLong = 60;
  constexpr unsigned kHourLong = 3600;
  clock_ = 0;
  ++seconds_;
  alarm(1);
  if (seconds_ % kMinuteLong == 0) {
    alarm(2);
  }
  if (seconds_ >= kHourLong) {
    seconds_ = 0;
    alarm(3);
  }
  tick();
}

void Rtc4513::alarm(unsigned period) {
  const bool stands = on(kConditions, 0) || on(kConditions, 1);
  alarmed_ = alarmed_ || (!stands && (registers_[kAlarm] >> 2 & 3U) == period);
}

void Rtc4513::tick() {
  if (on(kConditions, 0) || on(kConditions, 1)) {
    return;
  }
  if (on(kControl, 0)) {
    held_back_ = true;
    return;
  }
  changed_ = true;
  next_second();
}

// A digit goes on, also one that isn't decimal. False if it was the last.
bool Rtc4513::count_up(Register number) {
  constexpr unsigned kOdd = 12;
  const unsigned value = digit(number, 15);
  if (value > 8 && value != kOdd) {
    return false;
  }
  put(number, 15, value + 1);
  return true;
}

void Rtc4513::next_second() {
  if (count_up(kSecond)) {
    return;
  }
  put(kSecond, 15, 0);
  if (const unsigned tens = digit(kSeconds, 7); tens < 5) {
    put(kSeconds, 7, tens + 1);
    return;
  }
  put(kSeconds, 7, 0);
  next_minute();
}

void Rtc4513::next_minute() {
  if (count_up(kMinute)) {
    return;
  }
  put(kMinute, 15, 0);
  if (const unsigned tens = digit(kMinutes, 7); tens < 5) {
    put(kMinutes, 7, tens + 1);
    return;
  }
  put(kMinutes, 7, 0);
  next_hour();
}

void Rtc4513::next_hour() {
  const unsigned hour = digit(kHour, 15);
  const unsigned tens = digit(kHours, 3);
  const unsigned after = hour & 1 ? 0 : 1; // what follows the last digit: nought, if it was an odd one
  if (on(kConditions, 2)) {                // 24 hours
    if (tens >= 2 && (hour == 3 || (hour & 4) != 0)) {
      put(kHour, 15, after);
      put(kHours, 3, 0);
      next_day();
    } else if (!count_up(kHour)) {
      put(kHour, 15, after);
      put(kHours, 3, tens + 1);
    }
    return;
  }
  if (tens == 0) {
    if (!count_up(kHour)) {
      put(kHour, 15, after);
      put(kHours, 3, 1);
    }
    return;
  }
  if ((hour & 1) != 0) {
    turn(kHours, 2, !on(kHours, 2));
  }
  if (hour < 2 || hour == 4 || hour == 5 || hour == 8 || hour == 12) {
    put(kHour, 15, hour + 1);
  } else {
    put(kHour, 15, after);
    put(kHours, 3, tens ^ 1);
  }
  if (!on(kHours, 2) && (digit(kHour, 15) & 1) == 0) {
    next_day();
  }
}

bool Rtc4513::is_last_day() const {
  constexpr std::array<std::uint8_t, 32> kLengths = {30, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31, 30, 31, 30,
                                                     31, 30, 31, 30, 31, 30, 31, 30, 31, 30, 31, 30, 31, 30, 31, 30};
  unsigned length = kLengths[digit(kMonths, 1) << 4 | digit(kMonth, 15)];
  if (length == 28 && ((registers_[kYear] - ((registers_[kYears] & 1) != 0 ? 2U : 0U)) & 3) == 0) {
    ++length;
  }
  const unsigned day = digit(kDay, 15);
  const unsigned tens = digit(kDays, 3);
  switch (length) {
  case 28:
    return tens == 3 || (tens == 2 && day >= 8);
  case 29:
    return tens == 3 || (tens == 2 && day > 8 && day != 12);
  case 30:
    return tens == 3 || (tens == 2 && (day == 10 || day == 14));
  default:
    return tens == 3 && (day & 3) != 0;
  }
}

void Rtc4513::next_day() {
  if (!on(kControl, 1)) {
    return;
  }
  const unsigned weekday = digit(kWeekday, 7);
  put(kWeekday, 7, weekday == 6 ? 0 : weekday + 1);
  if (is_last_day()) {
    put(kDay, 15, 1);
    put(kDays, 3, 0);
    next_month();
    return;
  }
  const unsigned day = digit(kDay, 15);
  if (!count_up(kDay)) {
    put(kDay, 15, day & 1 ? 0 : 1);
    put(kDays, 3, digit(kDays, 3) + 1);
  }
}

void Rtc4513::next_month() {
  const unsigned month = digit(kMonth, 15);
  const unsigned after = month & 1 ? 0 : 1;
  if (digit(kMonths, 1) != 0 && (month & 2) != 0) {
    put(kMonth, 15, after);
    put(kMonths, 1, 0);
    next_year();
  } else if (!count_up(kMonth)) {
    put(kMonth, 15, after);
    put(kMonths, 1, digit(kMonths, 1) ^ 1);
  }
}

void Rtc4513::next_year() {
  const unsigned year = digit(kYear, 15);
  if (count_up(kYear)) {
    return;
  }
  put(kYear, 15, year & 1 ? 0 : 1);
  const unsigned tens = digit(kYears, 15);
  if (!count_up(kYears)) {
    put(kYears, 15, tens & 1 ? 0 : 1);
  }
}

// ---- the registers ----

std::uint8_t Rtc4513::read_register(unsigned number) {
  const std::uint8_t value = registers_[number];
  const auto mark = static_cast<std::uint8_t>(changed_ ? 8 : 0);
  switch (number) {
  case kMinutes:
  case kHours:
  case kDays:
  case kMonths:
  case kWeekday:
    return static_cast<std::uint8_t>((value & 7) | mark);
  case kControl: {
    const bool seen = std::exchange(alarmed_, false) && !on(kAlarm, 0);
    return static_cast<std::uint8_t>((value & 0x0B) | (seen ? 4 : 0));
  }
  default:
    return value & 15;
  }
}

void Rtc4513::write_register(unsigned number, std::uint8_t value) {
  constexpr std::array<std::uint8_t, kKept> kMasks = {15, 15, 15, 7, 15, 7, 15, 7, 15, 7, 15, 15, 7, 11, 15, 15};
  const bool was_held = on(kControl, 0);
  registers_[number] = value & kMasks[number];
  if (number == kHours || number == kConditions) {
    if (on(kConditions, 2)) { // 24 hours have no afternoon
      turn(kHours, 2, false);
    } else {
      turn(kHours, 1, false);
    }
  }
  if (number == kControl && was_held && !on(kControl, 0) && std::exchange(held_back_, false)) {
    next_second();
  }
  if (number == kConditions && on(kConditions, 0)) {
    put(kSecond, 15, 0);
    put(kSeconds, 7, 0);
  }
}

// ---- the port ----

void Rtc4513::busy() {
  constexpr std::uint8_t kTime = 8;
  ready_ = false;
  wait_ = kTime;
}

std::uint8_t Rtc4513::read(unsigned address, std::uint8_t open) {
  switch (address & 3) {
  case 0:
    return chosen_;
  case 1: {
    if (chosen_ != 1 || !ready_) {
      return 0;
    }
    if (mode_ != Mode::Read) {
      return mode_ == Mode::Write ? digit_ : std::uint8_t{0};
    }
    busy();
    const std::uint8_t value = read_register(place_);
    place_ = (place_ + 1) & 15;
    return value;
  }
  case 2:
    return ready_ ? 0x80 : 0;
  default:
    return open;
  }
}

void Rtc4513::write(unsigned address, std::uint8_t value) {
  constexpr std::uint8_t kToWrite = 0x03;
  constexpr std::uint8_t kToRead = 0x0C;
  value &= 15;
  if ((address & 3) == 0) {
    chosen_ = value & 3;
    if (chosen_ != 1) {
      mode_ = Mode::Command;
      place_ = 0;
      changed_ = false;
      turn(kConditions, 0, false);
      turn(kConditions, 3, false);
    }
    ready_ = true;
    return;
  }
  if ((address & 3) != 1 || chosen_ != 1 || !ready_) {
    return;
  }
  switch (mode_) {
  case Mode::Command:
    if (value != kToWrite && value != kToRead) {
      return;
    }
    mode_ = Mode::Place;
    break;
  case Mode::Place:
    mode_ = digit_ == kToWrite ? Mode::Write : Mode::Read;
    place_ = value;
    break;
  case Mode::Write:
    write_register(place_, value);
    place_ = (place_ + 1) & 15;
    break;
  case Mode::Read:
    return;
  }
  digit_ = value;
  busy();
}

void Rtc4513::sync_state(emu::StateArchive& archive) {
  archive.section("rtc4513", 1, [&] {
    archive.sync("clock", clock_);
    archive.sync("seconds", seconds_);
    archive.sync("chosen", chosen_);
    archive.sync("mode", mode_);
    archive.sync("digit", digit_);
    archive.sync("place", place_);
    archive.sync("wait", wait_);
    archive.sync("ready", ready_);
    archive.sync("changed", changed_);
    archive.sync("alarmed", alarmed_);
    archive.sync("held_back", held_back_);
    place_ &= 15;
  });
}

} // namespace vitrine::devices
