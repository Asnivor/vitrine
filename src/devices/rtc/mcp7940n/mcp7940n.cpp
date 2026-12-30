// SPDX-License-Identifier: BSD-2-Clause AND GPL-3.0-or-later
// Copyright (c) 2021 Michael Steil
// Derived from: the Commander X16 emulator (github.com/X16Community/x16-emulator) @ 15ebcbbf45, src/rtc.c, 2-clause BSD
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/rtc/mcp7940n/mcp7940n.h"

#include <cstddef>

namespace vitrine::devices {
namespace {

enum Register : int { kSeconds = 0, kMinutes = 1, kHours = 2, kWeekday = 3, kDay = 4, kMonth = 5, kYear = 6 };

constexpr int kMemory = 0x20; // 64 bytes from here
constexpr int kMemoryEnd = 0x60;

constexpr int kOscillator = 0x80;    // in the seconds: it is to run
constexpr int kTwelveHours = 0x40;   // in the hours
constexpr int kAfternoon = 0x20;     // there too
constexpr int kRunning = 0x20;       // in the weekday: it does run
constexpr int kBatteryEnable = 0x08; // there too
constexpr int kLeapYear = 0x20;      // in the month

int to_bcd(int value) { return ((value / 10) << 4) | (value % 10); }
int from_bcd(int value) { return (value >> 4) * 10 + (value & 0x0F); }

} // namespace

void Mcp7940n::set_time(const Time& time) {
  time_ = time;
  cycles_ = 0;
  running_ = true;
}

void Mcp7940n::advance(std::uint64_t cycles) {
  if (!running_) {
    return;
  }
  cycles_ += cycles;
  while (cycles_ >= cycles_per_second_) {
    cycles_ -= cycles_per_second_;
    count_second();
  }
}

void Mcp7940n::count_second() {
  // Each returns true when it has started again and the next is to count
  const auto carry = [](int& value, int first, int last) {
    ++value;
    if (value <= last) {
      return false;
    }
    value = first;
    return true;
  };
  if (!carry(time_.second, 0, 59) || !carry(time_.minute, 0, 59) || !carry(time_.hour, 0, 23)) {
    return;
  }
  static_cast<void>(carry(time_.weekday, 1, 7));
  static constexpr std::array<int, 12> kDays{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  const auto month = static_cast<std::size_t>(time_.month - 1);
  int days = month < kDays.size() ? kDays[month] : 31;
  if (time_.month == 2 && time_.year % 4 == 0) { // it knows only the years from 2000 to 2099
    ++days;
  }
  if (carry(time_.day, 1, days) && carry(time_.month, 1, 12)) {
    static_cast<void>(carry(time_.year, 0, 99));
  }
}

std::uint8_t Mcp7940n::peek(int reg) const {
  int value = 0;
  switch (reg) {
  case kSeconds:
    value = to_bcd(time_.second) | (running_ ? kOscillator : 0);
    break;
  case kMinutes:
    value = to_bcd(time_.minute);
    break;
  case kHours:
    value = to_bcd(time_.hour);
    if (twelve_hours_) {
      const int hour = time_.hour % 12;
      value = to_bcd(hour == 0 ? 12 : hour) | (time_.hour >= 12 ? kAfternoon : 0) | kTwelveHours;
    }
    break;
  case kWeekday:
    value = time_.weekday | (battery_ ? kBatteryEnable : 0) | (running_ ? kRunning : 0);
    break;
  case kDay:
    value = to_bcd(time_.day);
    break;
  case kMonth:
    value = to_bcd(time_.month) | (time_.year % 4 == 0 ? kLeapYear : 0);
    break;
  case kYear:
    value = to_bcd(time_.year);
    break;
  default:
    if (reg >= kMemory && reg < kMemoryEnd) {
      value = memory_[static_cast<std::size_t>(reg - kMemory)];
    } else if (reg >= kMemoryEnd) {
      value = 0xFF;
    }
    break;
  }
  return static_cast<std::uint8_t>(value);
}

void Mcp7940n::step_pointer() {
  ++pointer_;
  // Registers and memory each go round by themselves
  if (pointer_ == kMemory) {
    pointer_ = 0;
  } else if (pointer_ == kMemoryEnd) {
    pointer_ = kMemory;
  }
}

std::uint8_t Mcp7940n::read() {
  const std::uint8_t value = peek(pointer_);
  step_pointer();
  return value;
}

void Mcp7940n::write(std::uint8_t value) {
  if (first_byte_) {
    first_byte_ = false;
    pointer_ = value & 0x7F;
    return;
  }
  write_register(pointer_, value);
  step_pointer();
}

void Mcp7940n::write_register(int reg, std::uint8_t value) {
  switch (reg) {
  case kSeconds:
    running_ = (value & kOscillator) != 0;
    time_.second = from_bcd(value & 0x7F) % 60;
    cycles_ = 0;
    break;
  case kMinutes:
    time_.minute = from_bcd(value & 0x7F) % 60;
    break;
  case kHours:
    twelve_hours_ = (value & kTwelveHours) != 0;
    if (twelve_hours_) {
      time_.hour = from_bcd(value & 0x1F) % 12 + ((value & kAfternoon) != 0 ? 12 : 0);
    } else {
      time_.hour = from_bcd(value & 0x3F) % 24;
    }
    break;
  case kWeekday:
    time_.weekday = value & 7;
    battery_ = (value & kBatteryEnable) != 0;
    break;
  case kDay:
    time_.day = from_bcd(value & 0x3F);
    break;
  case kMonth:
    time_.month = from_bcd(value & 0x1F);
    break;
  case kYear:
    time_.year = from_bcd(value) % 100;
    break;
  default:
    if (reg >= kMemory && reg < kMemoryEnd) {
      memory_[static_cast<std::size_t>(reg - kMemory)] = value;
    }
    break;
  }
}

void Mcp7940n::sync_state(emu::StateArchive& archive) {
  archive.section("Mcp7940n", 1, [&] {
    archive.sync("cycles", cycles_);
    archive.sync("year", time_.year);
    archive.sync("month", time_.month);
    archive.sync("day", time_.day);
    archive.sync("weekday", time_.weekday);
    archive.sync("hour", time_.hour);
    archive.sync("minute", time_.minute);
    archive.sync("second", time_.second);
    archive.sync("running", running_);
    archive.sync("battery", battery_);
    archive.sync("twelve_hours", twelve_hours_);
    archive.sync("first_byte", first_byte_);
    archive.sync("pointer", pointer_);
    archive.sync_array("memory", std::span(memory_));
  });
}

} // namespace vitrine::devices
