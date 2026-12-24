// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/rtc/mm58167/mm58167.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <span>

namespace vitrine::devices {
namespace {

enum Counter : std::size_t { kMillisecond, kHundredth, kSecond, kMinute, kHour, kWeekday, kDay, kMonth };

// Bits of the interrupt registers.
constexpr std::uint8_t kCompare = 0x01;
constexpr std::uint8_t kTenth = 0x02;
constexpr std::uint8_t kEachSecond = 0x04;
constexpr std::uint8_t kEachMinute = 0x08;
constexpr std::uint8_t kEachHour = 0x10;
constexpr std::uint8_t kEachDay = 0x20;
constexpr std::uint8_t kEachWeek = 0x40;
constexpr std::uint8_t kEachMonth = 0x80;

constexpr std::array<int, 13> kDays{31, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
constexpr std::array<int, 8> kLowest{0, 0, 0, 0, 0, 1, 1, 1};

std::uint8_t to_bcd(int value) { return static_cast<std::uint8_t>(value / 10 << 4 | value % 10); }
int from_bcd(std::uint8_t value) { return (value >> 4) * 10 + (value & 15); }

} // namespace

void Mm58167::set_time(int month, int day, int day_of_week, int hour, int minute, int second) {
  counters_ = {0, 0, second, minute, hour, day_of_week, day, month};
  fraction_ = 0;
}

bool Mm58167::start(std::string_view date_time) {
  constexpr std::string_view kShape = "0000-00-00 00:00:00";
  if (date_time.size() != kShape.size()) {
    return false;
  }
  for (std::size_t i = 0; i < kShape.size(); ++i) {
    const bool digit = date_time[i] >= '0' && date_time[i] <= '9';
    if (kShape[i] == '0' ? !digit : date_time[i] != kShape[i]) {
      return false;
    }
  }
  const auto number = [&](std::size_t at) { return 10 * (date_time[at] - '0') + (date_time[at + 1] - '0'); };
  const int year = number(0) * 100 + number(2);
  const int hour = number(11);
  const int minute = number(14);
  const int second = number(17);
  const std::chrono::year_month_day date{std::chrono::year{year}, std::chrono::month{static_cast<unsigned>(number(5))},
                                         std::chrono::day{static_cast<unsigned>(number(8))}};
  if (!date.ok() || hour > 23 || minute > 59 || second > 59) {
    return false;
  }
  const auto weekday = std::chrono::weekday(std::chrono::sys_days(date)).c_encoding();
  set_time(number(5), number(8), static_cast<int>(weekday) + 1, hour, minute, second);
  return true;
}

void Mm58167::advance(std::int64_t microseconds) {
  constexpr std::int64_t kMillisecondTime = 1000;
  fraction_ += microseconds;
  while (fraction_ >= kMillisecondTime) {
    fraction_ -= kMillisecondTime;
    count_millisecond();
  }
}

void Mm58167::count_millisecond() {
  rolled_over_ = true;
  std::uint8_t passed = 0;
  // One counter carries into the next; the week's and the month's both take the hours' carry.
  const auto count = [this](Counter counter, int end) {
    int& value = counters_[counter];
    if (++value < end) {
      return false;
    }
    value = kLowest[counter];
    return true;
  };
  if (count(kMillisecond, 10)) {
    const bool second = count(kHundredth, 100);
    if (counters_[kHundredth] % 10 == 0) {
      passed |= kTenth;
    }
    if (second) {
      passed |= kEachSecond;
      if (count(kSecond, 60)) {
        passed |= kEachMinute;
        if (count(kMinute, 60)) {
          passed |= kEachHour;
          if (count(kHour, 24)) {
            passed |= kEachDay;
            if (count(kWeekday, 8)) {
              passed |= kEachWeek;
            }
            const auto month = static_cast<std::size_t>(std::clamp(counters_[kMonth], 1, 12));
            if (count(kDay, kDays[month] + 1)) {
              passed |= kEachMonth;
              (void)count(kMonth, 13);
            }
          }
        }
      }
    }
  }
  const bool matches = compares();
  if (matches && !matched_) {
    passed |= kCompare;
  }
  matched_ = matches;
  status_ = static_cast<std::uint8_t>(status_ | (passed & control_));
}

// A byte of the RAM with its two top bits set in a digit matches anything there.
bool Mm58167::compares() const {
  for (int address = 0; address < 8; ++address) {
    const auto latch = latches_[static_cast<std::size_t>(address)];
    const auto time = peek(address);
    const bool high = (latch & 0xC0) == 0xC0 || (latch & 0xF0) == (time & 0xF0);
    const bool low = (latch & 0x0C) == 0x0C || (latch & 0x0F) == (time & 0x0F);
    if (!high || !low) {
      return false;
    }
  }
  return true;
}

std::uint8_t Mm58167::peek(int address) const {
  const int reg = address & (kRegisters - 1);
  if (reg == 0) {
    return static_cast<std::uint8_t>(counters_[kMillisecond] << 4);
  }
  if (reg < 8) {
    return to_bcd(counters_[static_cast<std::size_t>(reg)]);
  }
  if (reg < 16) {
    return latches_[static_cast<std::size_t>(reg - 8)];
  }
  switch (reg) {
  case 0x10: return status_;
  case 0x11: return control_;
  case 0x14: return rolled_over_ ? 0x01 : 0x00;
  default: return 0;
  }
}

std::uint8_t Mm58167::read(int address) {
  const auto value = peek(address);
  switch (address & (kRegisters - 1)) {
  case 0x10: status_ = 0; break;
  case 0x14: rolled_over_ = false; break;
  default: break;
  }
  return value;
}

void Mm58167::write(int address, std::uint8_t value) {
  const int reg = address & (kRegisters - 1);
  if (reg == 0) {
    counters_[kMillisecond] = (value >> 4) % 10;
    return;
  }
  if (reg < 8) {
    counters_[static_cast<std::size_t>(reg)] = from_bcd(value);
    return;
  }
  if (reg < 16) {
    latches_[static_cast<std::size_t>(reg - 8)] = value;
    return;
  }
  switch (reg) {
  case 0x11: control_ = value; break;
  case 0x12:
  case 0x13:
    for (std::size_t i = 0; i < counters_.size(); ++i) {
      if ((value & (1u << i)) == 0) {
        continue;
      }
      if (reg == 0x12) {
        counters_[i] = kLowest[i];
      } else {
        latches_[i] = 0;
      }
    }
    break;
  case 0x15:
    counters_[kMillisecond] = 0;
    counters_[kHundredth] = 0;
    counters_[kSecond] = 0;
    fraction_ = 0;
    break;
  default: break;
  }
}

void Mm58167::sync_state(emu::StateArchive& archive) {
  archive.section("Mm58167", 1, [&] {
    archive.sync_array("counters", std::span(counters_));
    archive.sync_array("latches", std::span(latches_));
    archive.sync("fraction", fraction_);
    archive.sync("status", status_);
    archive.sync("control", control_);
    archive.sync("rolled_over", rolled_over_);
    archive.sync("matched", matched_);
  });
}

} // namespace vitrine::devices
