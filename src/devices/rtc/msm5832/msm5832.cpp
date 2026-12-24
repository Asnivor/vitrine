// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// From Oki's MSM5832RS data sheet: the registers (S1 to Y10), HOLD, READ and WRITE, the 24-hour and PM bits in H10 and
// the leap year's bit in D10.

#include "devices/rtc/msm5832/msm5832.h"

#include <chrono>
#include <cstddef>

namespace vitrine::devices {
namespace {

constexpr int kHourTens = 5;
constexpr int kWeekday = 6;
constexpr int kDayTens = 8;
constexpr int kLastRegister = 12;
constexpr int kReference = 15; // (its 1024 Hz and slower signals, which nothing here is wired to)

constexpr std::uint8_t kPm = 0x04;
constexpr std::uint8_t kTwentyFour = 0x08;
constexpr std::uint8_t kLeapYear = 0x04;

// The MSM6242's registers: the weekday is after the date there, and three more control it.
constexpr int k6242Weekday = 12;
constexpr int k6242Hold = 13;
constexpr int k6242Mode = 15;
constexpr std::uint8_t k6242Rest = 0x01;
constexpr std::uint8_t k6242TwentyFour = 0x04;

int register_of_6242(int reg) { return reg < kWeekday ? reg : reg == kWeekday ? k6242Weekday : reg - 1; }

} // namespace

bool Msm5832::start(std::string_view date_time) {
  constexpr std::string_view kShape = "0000-00-00 00:00:00";
  if (date_time.size() != kShape.size()) {
    return false;
  }
  for (std::size_t i = 0; i < kShape.size(); ++i) {
    const bool is_digit = date_time[i] >= '0' && date_time[i] <= '9';
    if (kShape[i] == '0' ? !is_digit : date_time[i] != kShape[i]) {
      return false;
    }
  }
  const auto number = [&](std::size_t at) { return 10 * (date_time[at] - '0') + (date_time[at + 1] - '0'); };
  const int year = number(0) * 100 + number(2);
  const std::chrono::year_month_day date{std::chrono::year{year},
                                         std::chrono::month{static_cast<unsigned>(number(5))},
                                         std::chrono::day{static_cast<unsigned>(number(8))}};
  if (!date.ok() || number(11) > 23 || number(14) > 59 || number(17) > 59) {
    return false;
  }
  const auto weekday = std::chrono::weekday(std::chrono::sys_days(date)).c_encoding();
  clock_.set_time(year % 100, number(5), number(8), number(11), number(14), number(17), static_cast<int>(weekday));
  return true;
}

void Msm5832::set_lines(int address, bool hold, bool read, bool write) {
  if (write_ && !write) {
    store(address_, data_); // the data is taken as WRITE goes
  }
  address_ = address & 0x0F;
  read_ = read;
  write_ = write;
  if (hold_ != hold) {
    hold_ = hold;
    clock_.write(k6242Hold, hold ? 1 : 0);
  }
}

std::uint8_t Msm5832::data() const { return read_ ? digit(address_) : std::uint8_t{0x0F}; }

bool Msm5832::leap_year() const {
  return (clock_.read(register_of_6242(12)) * 10 + clock_.read(register_of_6242(11))) % 4 == 0;
}

std::uint8_t Msm5832::digit(int reg) const {
  if (reg > kLastRegister) {
    return reg == kReference ? 0x00 : 0x0F;
  }
  int value = clock_.read(register_of_6242(reg));
  if (reg == kHourTens && twenty_four_) {
    value |= kTwentyFour;
  } else if (reg == kDayTens && leap_year()) {
    value |= kLeapYear;
  }
  return static_cast<std::uint8_t>(value);
}

void Msm5832::store(int reg, std::uint8_t value) {
  if (reg > kLastRegister) {
    return;
  }
  if (reg == kHourTens) {
    const bool twenty_four = (value & kTwentyFour) != 0;
    if (twenty_four != twenty_four_) {
      twenty_four_ = twenty_four;
      const std::uint8_t mode = twenty_four ? k6242TwentyFour : std::uint8_t{0};
      clock_.write(k6242Mode, static_cast<std::uint8_t>(mode | k6242Rest));
      clock_.write(k6242Mode, mode);
    }
    value = static_cast<std::uint8_t>(value & (twenty_four ? 0x03 : kPm | 0x01));
  }
  clock_.write(register_of_6242(reg), value);
}

void Msm5832::sync_state(emu::StateArchive& archive, const std::string& name) {
  archive.section(name, 1, [&] {
    clock_.sync_state(archive, "calendar");
    archive.sync("address", address_);
    archive.sync("hold", hold_);
    archive.sync("read", read_);
    archive.sync("write", write_);
    archive.sync("twenty_four", twenty_four_);
    archive.sync("data", data_);
  });
}

} // namespace vitrine::devices
