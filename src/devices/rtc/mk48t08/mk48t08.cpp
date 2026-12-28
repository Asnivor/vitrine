// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/rtc/mk48t08/mk48t08.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

constexpr std::uint8_t kWrites = 0x80;  // the control register: the registers are the program's to set
constexpr std::uint8_t kReads = 0x40;   // and they stand still while it reads them
constexpr std::uint8_t kStopped = 0x80; // with the seconds

constexpr std::uint8_t to_digits(unsigned value) {
  return static_cast<std::uint8_t>((value / 10 % 10) << 4 | value % 10);
}
constexpr unsigned from_digits(unsigned digits) { return (digits >> 4) * 10 + (digits & 15); }

} // namespace

void Mk48t08::set_time(int year, int month, int day, int weekday, int hour, int minute, int second) {
  const std::array<int, kFields> values = {second, minute, hour, weekday, day, month, year % 100};
  std::ranges::transform(values, time_.begin(), [](int value) { return to_digits(static_cast<unsigned>(value)); });
  memory_[kClock] = 0;
  show();
}

void Mk48t08::show() {
  if ((memory_[kClock] & (kWrites | kReads)) == 0) {
    std::ranges::copy(time_, memory_.begin() + kClock + 1);
  }
}

// True when it begins again.
bool Mk48t08::count_up(Field field, unsigned last, unsigned first) {
  const unsigned value = from_digits(time_[field]);
  time_[field] = to_digits(value >= last ? first : value + 1);
  return value >= last;
}

unsigned Mk48t08::days() const {
  constexpr std::array<std::uint8_t, 12> kDays = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  const unsigned month = std::clamp(from_digits(time_[kMonth]), 1U, 12U);
  return kDays[month - 1] + (month == 2 && from_digits(time_[kYear]) % 4 == 0 ? 1U : 0U);
}

void Mk48t08::tick() {
  if ((time_[kSecond] & kStopped) != 0) {
    return;
  }
  if (count_up(kSecond, 59, 0) && count_up(kMinute, 59, 0) && count_up(kHour, 23, 0)) {
    count_up(kWeekday, 7, 1);
    if (count_up(kDay, days(), 1) && count_up(kMonth, 12, 1)) {
      count_up(kYear, 99, 0);
    }
  }
  show();
}

void Mk48t08::write(std::size_t address, std::uint8_t value) {
  address &= kSize - 1;
  const bool sets = address == kClock && (memory_[kClock] & kWrites) != 0 && (value & kWrites) == 0;
  memory_[address] = value;
  if (sets) {
    constexpr std::array<std::uint8_t, kFields> kMasks = {0xFF, 0x7F, 0x3F, 0x07, 0x3F, 0x1F, 0xFF};
    std::ranges::transform(std::span(memory_).subspan<kClock + 1>(), kMasks, time_.begin(),
                           [](std::uint8_t digits, std::uint8_t mask) { return std::uint8_t(digits & mask); });
  }
  if (address == kClock) {
    show();
  }
}

void Mk48t08::sync_state(emu::StateArchive& archive) {
  archive.section("mk48t08", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync_array("time", std::span(time_));
  });
}

} // namespace vitrine::devices
