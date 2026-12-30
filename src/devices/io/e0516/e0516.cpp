// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/machine/e0516.cpp, e0516.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/io/e0516/e0516.h"

#include <chrono>
#include <cstdio>
#include <span>
#include <string>

namespace vitrine::devices {
namespace {

constexpr int kAddressBits = 4;
constexpr int kRegisterBits = 8;
constexpr std::uint8_t kReadCommand = 0x01;
constexpr std::size_t kAllRegisters = 7;

int days_in_month(int year, int month) {
  constexpr std::array<int, 12> kDays = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (month < 1 || month > 12) {
    return 31;
  }
  return month == 2 && year % 4 == 0 ? 29 : kDays[static_cast<std::size_t>(month - 1)];
}

std::uint8_t to_bcd(std::uint8_t value) { return static_cast<std::uint8_t>(((value / 10) << 4) | (value % 10)); }
std::uint8_t from_bcd(std::uint8_t value) { return static_cast<std::uint8_t>((value >> 4) * 10 + (value & 0x0F)); }

} // namespace

bool E0516::start(std::string_view date_time) {
  int year = 0;
  int month = 0;
  int day = 0;
  int hour = 0;
  int minute = 0;
  int second = 0;
  char extra = '\0';
  const std::string text(date_time);
  if (std::sscanf(text.c_str(), "%d-%d-%d %d:%d:%d%c", &year, &month, &day, &hour, &minute, &second, &extra) != 6) {
    return false;
  }
  if (year < 0 || year > 9999 || month < 1 || month > 12 || day < 1 || day > days_in_month(year, month) || hour < 0 ||
      hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59) {
    return false;
  }
  const std::chrono::year_month_day date{std::chrono::year{year}, std::chrono::month{static_cast<unsigned>(month)},
                                         std::chrono::day{static_cast<unsigned>(day)}};
  const std::chrono::weekday weekday{std::chrono::sys_days{date}};
  registers_ = {static_cast<std::uint8_t>(hour),       static_cast<std::uint8_t>(minute),
                static_cast<std::uint8_t>(day),        static_cast<std::uint8_t>(month),
                static_cast<std::uint8_t>(year % 100), static_cast<std::uint8_t>(weekday.iso_encoding()),
                static_cast<std::uint8_t>(second)};
  return true;
}

void E0516::run_to(std::int64_t now) {
  while (now - second_start_ >= clock_hz_) {
    second_start_ += clock_hz_;
    count_second();
  }
}

void E0516::count_second() {
  const auto carry = [this](Register which, int limit, std::uint8_t first) {
    if (registers_[which] < limit) {
      ++registers_[which];
      return false;
    }
    registers_[which] = first;
    return true;
  };
  if (!carry(kSecond, 59, 0) || !carry(kMinute, 59, 0) || !carry(kHour, 23, 0)) {
    return;
  }
  carry(kWeekday, 7, 1);
  if (carry(kDay, days_in_month(registers_[kYear], registers_[kMonth]), 1) && carry(kMonth, 12, 1)) {
    carry(kYear, 99, 0);
  }
}

void E0516::set_select(bool selected) {
  if (selected && !selected_) {
    phase_ = Phase::Address;
    bits_ = 0;
    command_ = 0;
    shift_ = 0;
    data_out_ = true;
  }
  selected_ = selected;
}

void E0516::set_clock(bool level) {
  if (level == clock_) {
    return;
  }
  clock_ = level;
  if (!selected_) {
    return;
  }
  if (level && phase_ == Phase::Address) {
    clock_address();
  } else if (level && phase_ == Phase::Write) {
    clock_write();
  } else if (!level && phase_ == Phase::Read && waiting_) {
    waiting_ = false;
  } else if (!level && phase_ == Phase::Read) {
    const bool all = (command_ >> 1) == kAllRegisters;
    const auto place = all ? static_cast<std::size_t>(bits_ / kRegisterBits) : static_cast<std::size_t>(command_ >> 1);
    if (place < kRegisters && (all || bits_ < kRegisterBits)) {
      data_out_ = ((to_bcd(registers_[place]) >> (bits_ % kRegisterBits)) & 1) != 0;
      ++bits_;
    }
  }
}

void E0516::clock_address() {
  command_ = static_cast<std::uint8_t>((command_ << 1) | (data_in_ ? 1 : 0));
  ++bits_;
  if (bits_ == kAddressBits) {
    bits_ = 0;
    phase_ = (command_ & kReadCommand) != 0 ? Phase::Read : Phase::Write;
    waiting_ = phase_ == Phase::Read && !output_select_;
  }
}

void E0516::clock_write() {
  const bool all = (command_ >> 1) == kAllRegisters;
  const auto place = all ? static_cast<std::size_t>(bits_ / kRegisterBits) : static_cast<std::size_t>(command_ >> 1);
  if (place >= kRegisters || (!all && bits_ >= kRegisterBits)) {
    return;
  }
  shift_ = static_cast<std::uint8_t>((shift_ >> 1) | (data_in_ ? 0x80 : 0));
  ++bits_;
  if (bits_ % kRegisterBits == 0) {
    registers_[place] = from_bcd(shift_);
  }
}

void E0516::sync_state(emu::StateArchive& archive) {
  archive.section("e0516", 2, [&] {
    archive.sync("second_start", second_start_);
    archive.sync_array("registers", std::span(registers_));
    archive.sync("selected", selected_);
    archive.sync("clock", clock_);
    archive.sync("data_in", data_in_);
    archive.sync("data_out", data_out_);
    archive.sync("phase", phase_);
    archive.sync("bits", bits_);
    archive.sync("command", command_);
    archive.sync("shift", shift_);
    if (archive.section_version() >= 2) {
      archive.sync("waiting", waiting_);
    }
  });
}

} // namespace vitrine::devices
