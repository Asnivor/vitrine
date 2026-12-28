// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder, hap
// Derived from: MAME @ db241df3f0 src/devices/machine/upd1990a.cpp (serial protocol)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/io/upd1990a/upd1990a.h"

#include <algorithm>
#include <cstdint>

namespace vitrine::devices {
namespace {
enum Command { kHold, kShift, kSet, kRead };
constexpr int kMonthDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
} // namespace

void Upd1990a::advance(int cycles, int frequency) {
  if (command_ == kSet) {
    return;
  }
  fraction_ += cycles;
  while (fraction_ >= frequency) {
    fraction_ -= frequency;
    // Seconds through day are BCD. Month and weekday share the last byte.
    const int month = std::clamp(static_cast<int>(calendar_ >> 36), 1, 12);
    const int limits[] = {60, 60, 24, kMonthDays[month - 1] + 1};
    for (int byte = 0; byte < 4; ++byte) {
      const int offset = byte * 8;
      const int packed = (calendar_ >> offset) & 255;
      int value = (packed >> 4) * 10 + (packed & 15) + 1;
      const bool carry = value >= limits[byte];
      if (carry) {
        value = byte == 3 ? 1 : 0;
      }
      calendar_ &= ~(std::uint64_t{255} << offset);
      calendar_ |= static_cast<std::uint64_t>(value / 10 * 16 + value % 10) << offset;
      if (byte == 3) {
        const auto weekday = ((calendar_ >> 32 & 15) + 1) % 7;
        const auto next = static_cast<std::uint64_t>(carry ? month % 12 + 1 : month);
        calendar_ = (calendar_ & 0xFFFFFFFF) | (weekday << 32) | (next << 36);
      }
      if (!carry) {
        break;
      }
    }
  }
}

void Upd1990a::start(const StartTime& time) {
  calendar_ = static_cast<std::uint64_t>(time.month << 4 | time.weekday);
  for (const int part : {time.day, time.hour, time.minute, time.second}) {
    calendar_ = calendar_ << 8 | static_cast<std::uint64_t>(part / 10 << 4 | part % 10);
  }
}

void Upd1990a::pins(int data, bool strobe, bool clock) {
  if (strobe && !strobe_) {
    command_ = data & 7;
    if (command_ == kRead) {
      shift_ = calendar_;
    } else if (command_ == kSet) {
      calendar_ = shift_;
      fraction_ = 0;
    }
  }
  if (clock && !clock_ && command_ == kShift) {
    shift_ = (shift_ >> 1) | (static_cast<std::uint64_t>(data & 8) << 36);
  }
  strobe_ = strobe;
  clock_ = clock;
}

void Upd1990a::sync_state(emu::StateArchive& archive) {
  archive.section("upd1990a", 1, [&] {
    archive.sync("calendar", calendar_);
    archive.sync("shift", shift_);
    archive.sync("fraction", fraction_);
    archive.sync("command", command_);
    archive.sync("strobe", strobe_);
    archive.sync("clock", clock_);
  });
}
} // namespace vitrine::devices
