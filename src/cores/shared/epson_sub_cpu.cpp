// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (C) Curt Coder
//
// Derived from: MAME src/mame/epson/px8_m.cpp (GPL-2.0-or-later), its uPD7508: the commands, status bits and key codes.

#include "cores/shared/epson_sub_cpu.h"

#include <algorithm>
#include <charconv>

namespace vitrine::cores {
namespace {

// The status a command 02 reads.
constexpr std::uint8_t kIsStatus = 0xC0; // no key has such a code
constexpr std::uint8_t kSwitchOn = 0x01;
constexpr std::uint8_t kReset = 0x10;
constexpr std::uint8_t kFirstStart = 0x08;
constexpr std::uint8_t kSecond = 0x20;
constexpr std::uint8_t kAlarm = 0x02;
constexpr std::uint8_t kNothing = 0xBF;

constexpr std::uint8_t kDefaultDelay = 42;
constexpr std::uint8_t kDefaultInterval = 18;
constexpr std::uint8_t kLeave = 0x7F; // in a new time: this part stays

std::uint8_t to_bcd(int value) { return static_cast<std::uint8_t>(value / 10 * 16 + value % 10); }
std::uint8_t from_bcd(std::uint8_t value) { return static_cast<std::uint8_t>((value >> 4) * 10 + (value & 0x0F)); }

int days_in(int month, int year) {
  constexpr int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  return kDays[std::clamp(month, 1, 12) - 1] + (month == 2 && year % 4 == 0 ? 1 : 0);
}

// 0 for Sunday (Sakamoto's method)
int weekday_of(int year, int month, int day) {
  constexpr int kMonths[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  const int from = month < 3 ? year - 1 : year;
  return (from + from / 4 - from / 100 + from / 400 + kMonths[month - 1] + day) % 7;
}

} // namespace

bool EpsonSubCpu::power_on(std::string_view date_time) {
  constexpr std::size_t kLength = 19;
  if (date_time.size() != kLength) {
    return false;
  }
  const auto number = [&](std::size_t at, std::size_t digits) {
    int value = -1;
    const char* end = date_time.data() + at + digits;
    return std::from_chars(date_time.data() + at, end, value).ptr == end ? value : -1;
  };
  const int year = number(0, 4);
  const int month = number(5, 2);
  const int day = number(8, 2);
  const int hour = number(11, 2);
  const int minute = number(14, 2);
  const int second = number(17, 2);
  if (year < 1980 || year >= 2080 || month < 1 || month > 12 || day < 1 || day > days_in(month, year) || hour < 0 ||
      hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59) {
    return false;
  }
  clock_ = {static_cast<std::uint8_t>(year % 100),
            static_cast<std::uint8_t>(month),
            static_cast<std::uint8_t>(day),
            static_cast<std::uint8_t>(hour),
            static_cast<std::uint8_t>(minute),
            static_cast<std::uint8_t>(second),
            static_cast<std::uint8_t>(weekday_of(year, month, day))};
  alarm_ = {};
  start_keyboard();
  main_reset(false);
  status_ = kFirstStart;
  return true;
}

void EpsonSubCpu::start_keyboard() {
  keys_.clear();
  repeat_code_ = kNoKey;
  repeat_delay_ = kDefaultDelay;
  repeat_interval_ = kDefaultInterval;
  repeats_ = true;
  key_interrupts_ = true;
  one_key_ = false;
  second_interrupts_ = false;
  alarm_interrupts_ = false;
}

void EpsonSubCpu::main_reset(bool woken) {
  command_.clear();
  reply_.clear();
  keys_.clear();
  interrupt_ = false;
  power_off_ = false;
  switched_on_ = true;
  status_ = woken ? kSwitchOn : kReset;
}

void EpsonSubCpu::switch_off() {
  switched_on_ = false;
  raise_status(kIsStatus);
}

void EpsonSubCpu::raise_status(std::uint8_t bits) {
  status_ |= bits;
  interrupt_ = true;
}

std::size_t EpsonSubCpu::length_of(std::uint8_t command) const {
  switch (command) {
    case 0x04:
    case 0x14: return 2;
    case 0x0B: // the PX-8's voltages; the PX-4's have to do with its Stop key
    case 0x1B: return model_ == Model::PX8 ? 2 : 1;
    case 0x19: return 7;
    case 0x17: return 9;
    default: return 1;
  }
}

std::uint8_t EpsonSubCpu::exchange(std::uint8_t value) {
  if (reply_.empty()) {
    command_.push_back(value);
    if (command_.size() >= length_of(command_.front())) {
      execute();
      command_.clear();
    }
  }
  if (reply_.empty()) {
    return value;
  }
  const std::uint8_t next = reply_.front();
  reply_.erase(reply_.begin());
  return next;
}

void EpsonSubCpu::execute() {
  const std::uint8_t parameter = command_.size() > 1 ? command_[1] : std::uint8_t{0};
  switch (command_.front()) {
    case 0x01: power_off_ = true; break;
    case 0x02: read_status(); break;
    case 0x03:
      keys_.clear();
      repeat_code_ = kNoKey;
      repeat_delay_ = kDefaultDelay;
      repeat_interval_ = kDefaultInterval;
      key_interrupts_ = true;
      break;
    case 0x04: repeat_delay_ = parameter & 0x7F; break;
    case 0x14: repeat_interval_ = parameter & 0x7F; break;
    case 0x24: reply_.push_back(repeat_delay_); break;
    case 0x34: reply_.push_back(repeat_interval_); break;
    case 0x05: repeats_ = false; break;
    case 0x15: repeats_ = true; break;
    case 0x06: key_interrupts_ = false; break;
    case 0x16:
      key_interrupts_ = true;
      interrupt_ = interrupt_ || !keys_.empty();
      break;
    case 0x07: read_clock(); break;
    case 0x17: set_clock(); break;
    case 0x08: reply_.push_back(switched_on_ ? kSwitchOn : 0); break; // the power switch
    case 0x09: reply_.insert(reply_.end(), alarm_.begin(), alarm_.end()); break;
    case 0x19:
      for (std::size_t part = 0; part < alarm_.size(); ++part) {
        alarm_[part] = command_[1 + part] & 0x7F;
      }
      break;
    case 0x29: alarm_interrupts_ = false; break;
    case 0x39: alarm_interrupts_ = true; break;
    case 0x0A: reply_.push_back(switches_); break;
    case 0x0B: // the voltages at which it warns: these batteries are full
    case 0x1B: break;
    case 0x0C: // the battery
    case 0x1C:
      if (model_ == Model::PX4) {
        one_key_ = command_.front() == 0x1C;
      } else {
        reply_.push_back(command_.front() == 0x0C ? 0xF0 : 0xB8);
      }
      break;
    case 0x0E:
      if (model_ == Model::PX4) {
        keys_.clear();
        reply_.push_back(kNothing);
      }
      break;
    case 0x2C:                                // the analogue inputs, with nothing on them
    case 0x3C: reply_.push_back(0x00); break;
    case 0x0D: second_interrupts_ = false; break;
    case 0x1D: second_interrupts_ = true; break;
    case 0x0F: start_keyboard(); break;
    default: break;
  }
}

void EpsonSubCpu::read_status() {
  interrupt_ = false;
  if (status_ != 0) {
    const std::uint8_t power = switched_on_ ? kSwitchOn : std::uint8_t{0};
    reply_.push_back(static_cast<std::uint8_t>(kIsStatus | status_ | power));
    status_ = 0;
  } else if (!keys_.empty()) {
    reply_.push_back(keys_.front());
    keys_.erase(keys_.begin());
  } else {
    reply_.push_back(kNothing);
  }
  interrupt_ = key_interrupts_ && !keys_.empty();
}

void EpsonSubCpu::set_clock() {
  const auto part = [&](std::size_t index) { return static_cast<std::uint8_t>(command_[index] & kLeave); };
  if (part(1) != kLeave && part(2) != kLeave) {
    clock_.year = static_cast<std::uint8_t>((part(1) & 0x0F) * 10 + (part(2) & 0x0F));
  }
  std::uint8_t* const parts[] = {&clock_.month, &clock_.day, &clock_.hour, &clock_.minute, &clock_.second};
  for (std::size_t index = 0; index < std::size(parts); ++index) {
    if (part(3 + index) != kLeave) {
      *parts[index] = from_bcd(part(3 + index));
    }
  }
  if (part(8) != kLeave) {
    clock_.weekday = part(8) & 0x07;
  }
}

void EpsonSubCpu::read_clock() {
  reply_.push_back(static_cast<std::uint8_t>(clock_.year / 10));
  reply_.push_back(static_cast<std::uint8_t>(clock_.year % 10));
  for (const std::uint8_t part : {clock_.month, clock_.day, clock_.hour, clock_.minute, clock_.second}) {
    reply_.push_back(to_bcd(part));
  }
  reply_.push_back(clock_.weekday);
}

void EpsonSubCpu::key(std::uint8_t code) {
  if (keys_.size() >= (one_key_ ? 1 : kKeyRoom)) {
    return;
  }
  keys_.push_back(code);
  interrupt_ = interrupt_ || key_interrupts_;
}

bool EpsonSubCpu::run_to(std::int64_t now, const MatrixKeyboard& keyboard) {
  const bool scans = now >= next_scan_;
  if (scans) {
    next_scan_ = now + clock_hz_ / 100;
    scan(now, keyboard);
  }
  if (now >= next_second_) {
    if (next_second_ != 0) {
      count_second();
    }
    next_second_ = now + clock_hz_ - (next_second_ != 0 ? now - next_second_ : 0);
  }
  return scans;
}

// Row 0 is the two keys with codes of their own and the shifts, which send one as they go down and one as they come up.
void EpsonSubCpu::scan(std::int64_t now, const MatrixKeyboard& keyboard) {
  constexpr int kFirstShift = 2;
  constexpr std::uint8_t kLastSilent = 0x07; // Esc to PF5 don't repeat
  for (int row = 0; row < kRows; ++row) {
    const auto lines = static_cast<std::uint8_t>(keyboard.line(static_cast<std::size_t>(row)));
    const int changed = lines ^ down_[static_cast<std::size_t>(row)];
    down_[static_cast<std::size_t>(row)] = lines;
    for (int bit = 0; bit < 8; ++bit) {
      if (((changed >> bit) & 1) == 0) {
        continue;
      }
      const bool pressed = ((lines >> bit) & 1) != 0;
      if (row == 0 && bit >= kFirstShift) {
        key(static_cast<std::uint8_t>((pressed ? 0xB0 : 0xA0) | bit));
        continue;
      }
      const auto code = static_cast<std::uint8_t>(row == 0 ? 0x80 | bit : ((row - 1) << 4) | bit);
      if (pressed) {
        key(code);
        if (code > kLastSilent) {
          repeat_code_ = code;
          repeat_time_ = now + static_cast<std::int64_t>(clock_hz_) * repeat_delay_ / 64;
        }
      } else if (code == repeat_code_) {
        repeat_code_ = kNoKey;
      }
    }
  }
  if (repeats_ && repeat_code_ != kNoKey && now >= repeat_time_) {
    key(repeat_code_);
    repeat_time_ = now + static_cast<std::int64_t>(clock_hz_) * std::max<int>(repeat_interval_, 1) / 256;
  }
}

void EpsonSubCpu::count_second() {
  if (second_interrupts_) {
    raise_status(kSecond);
  }
  if (++clock_.second < 60) {
    return;
  }
  clock_.second = 0;
  count_minute();
  // The alarm: a month, day, hour, minute, tens of seconds and weekday, any of which may be left out.
  const std::uint8_t now[] = {to_bcd(clock_.month), to_bcd(clock_.day),  to_bcd(clock_.hour),
                              to_bcd(clock_.minute), alarm_[4], clock_.weekday};
  bool due = alarm_interrupts_;
  for (std::size_t part = 0; part < alarm_.size(); ++part) {
    due = due && (alarm_[part] == kLeave || alarm_[part] == now[part]);
  }
  if (due) {
    raise_status(kAlarm);
  }
}

void EpsonSubCpu::count_minute() {
  if (++clock_.minute < 60) {
    return;
  }
  clock_.minute = 0;
  if (++clock_.hour < 24) {
    return;
  }
  clock_.hour = 0;
  clock_.weekday = static_cast<std::uint8_t>((clock_.weekday + 1) % 7);
  if (++clock_.day <= days_in(clock_.month, clock_.year)) {
    return;
  }
  clock_.day = 1;
  if (++clock_.month <= 12) {
    return;
  }
  clock_.month = 1;
  clock_.year = static_cast<std::uint8_t>((clock_.year + 1) % 100);
}

void EpsonSubCpu::sync_state(emu::StateArchive& archive) {
  archive.section("upd7508", 1, [&] {
    archive.sync_vector("command", command_);
    archive.sync_vector("reply", reply_);
    archive.sync_vector("keys", keys_);
    archive.sync_array("down", std::span(down_));
    archive.sync("status", status_);
    archive.sync("interrupt", interrupt_);
    archive.sync("switched_on", switched_on_);
    archive.sync("power_off", power_off_);
    archive.sync("repeat_code", repeat_code_);
    archive.sync("repeat_time", repeat_time_);
    archive.sync("repeat_delay", repeat_delay_);
    archive.sync("repeat_interval", repeat_interval_);
    archive.sync("repeats", repeats_);
    archive.sync("key_interrupts", key_interrupts_);
    archive.sync("one_key", one_key_);
    archive.sync("second_interrupts", second_interrupts_);
    archive.sync("alarm_interrupts", alarm_interrupts_);
    archive.sync("year", clock_.year);
    archive.sync("month", clock_.month);
    archive.sync("day", clock_.day);
    archive.sync("hour", clock_.hour);
    archive.sync("minute", clock_.minute);
    archive.sync("second", clock_.second);
    archive.sync("weekday", clock_.weekday);
    archive.sync_array("alarm", std::span(alarm_));
    archive.sync("next_scan", next_scan_);
    archive.sync("next_second", next_second_);
  });
}

} // namespace vitrine::cores
