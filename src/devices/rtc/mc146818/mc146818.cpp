// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: b2 by Tom Seddon (github.com/tom-seddon/b2), src/beeb/src/MC146818.cpp, GPL-3.0

#include "devices/rtc/mc146818/mc146818.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

constexpr int kMicrosecondsPerSecond = 1'000'000;
constexpr std::array<int, 12> kDaysNormal = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
constexpr std::array<int, 12> kDaysLeap = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

// the bits software can't write: A's update-in-progress, and C and D
constexpr std::uint8_t read_only_mask(int reg) { return reg == 10 ? 0x80 : (reg == 12 || reg == 13) ? 0xFF : 0x00; }

} // namespace

Mc146818::Mc146818() {
  regs_[kB] = 0x02;  // 24-hour (b2's power-on)
  // A fixed start, so a movie's clock is the same on every run: the Master 128's launch year
  set_time(86, 1, 1, 4, 0, 0, 0);
}

int Mc146818::get(int reg) const {
  const int v = regs_[static_cast<std::size_t>(reg)];
  if (binary()) {
    return v;
  }
  return std::min(v >> 4, 9) * 10 + std::min(v & 0x0F, 9);
}

void Mc146818::set(int reg, int value) {
  regs_[static_cast<std::size_t>(reg)] =
      static_cast<std::uint8_t>(binary() ? value : (value % 10) + ((value / 10) % 10) * 16);
}

void Mc146818::set_clamped(int reg, int value, int lo, int hi) { set(reg, std::clamp(value, lo, hi)); }

bool Mc146818::inc(int reg, int max, int reset) {
  int n = get(reg) + 1;
  bool wrapped = false;
  if (n > max) {
    n = reset;
    wrapped = true;
  }
  set(reg, n);
  return wrapped;
}

int Mc146818::hours() const {
  if (hours24()) {
    return get(kHours);
  }
  const int raw = regs_[kHours];
  // 12-hour mode counts 1 to 12 with bit 7 for PM: 12 AM is midnight, 12 PM noon (the datasheet's Table 3).
  const int v = binary() ? (raw & 0x7F) : std::min((raw & 0x7F) >> 4, 9) * 10 + std::min(raw & 0x0F, 9);
  return v % 12 + ((raw & 0x80) != 0 ? 12 : 0);
}

void Mc146818::set_hours(int h) {
  h = std::clamp(h, 0, 23);
  if (hours24()) {
    set(kHours, h);
  } else {
    const int hour12 = h % 12;
    set(kHours, hour12 == 0 ? 12 : hour12);
    if (h >= 12) {
      regs_[kHours] |= 0x80;
    }
  }
}

void Mc146818::set_time(int year, int month, int day_of_month, int day_of_week, int hours24h, int minutes, int seconds) {
  set_clamped(kYear, year, 0, 99);
  set_clamped(kMonth, month, 1, 12);
  set_clamped(kDayOfMonth, day_of_month, 1, 31);
  set_clamped(kDayOfWeek, day_of_week, 1, 7);
  set_hours(hours24h);
  set_clamped(kMinutes, minutes, 0, 59);
  set_clamped(kSeconds, seconds, 0, 59);
}

void Mc146818::set_ram(std::span<const std::uint8_t> data) {
  for (int i = 0; i < kRamSize; ++i) {
    regs_[static_cast<std::size_t>(kRam + i)] = i < static_cast<int>(data.size()) ? data[static_cast<std::size_t>(i)] : 0;
  }
}

std::array<std::uint8_t, Mc146818::kRamSize> Mc146818::ram() const {
  std::array<std::uint8_t, kRamSize> r{};
  std::copy(regs_.begin() + kRam, regs_.end(), r.begin());
  return r;
}

std::uint8_t Mc146818::read() {
  if (reg_ == kD) {
    regs_[kD] |= 0x80;  // VRT: the battery is good
  }
  return regs_[reg_];
}

void Mc146818::write(std::uint8_t value) {
  const std::uint8_t ro = read_only_mask(reg_);
  regs_[reg_] = static_cast<std::uint8_t>((regs_[reg_] & ro) | (value & ~ro));
}

void Mc146818::tick() {
  if (counter_ > 0) {
    --counter_;
    return;
  }
  counter_ = kMicrosecondsPerSecond;
  if ((regs_[kB] & 0x80) != 0) {
    return;  // SET: the time is being written
  }
  if (!inc(kSeconds, 59, 0) || !inc(kMinutes, 59, 0)) {
    return;
  }
  int h = hours() + 1;
  const bool day = h > 23;
  set_hours(day ? 0 : h);
  if (!day) {
    return;
  }
  inc(kDayOfWeek, 7, 1);
  const int year = get(kYear);
  const int month = std::clamp(get(kMonth) - 1, 0, 11);
  const auto& days = (year & 3) == 0 ? kDaysLeap : kDaysNormal;
  if (!inc(kDayOfMonth, days[static_cast<std::size_t>(month)], 1) || !inc(kMonth, 12, 1)) {
    return;
  }
  inc(kYear, 99, 0);
}

void Mc146818::sync_state(emu::StateArchive& ar) {
  ar.section("MC146818", 1, [&] {
    ar.sync_array("regs", std::span(regs_));
    ar.sync("reg", reg_);
    ar.sync("counter", counter_);
  });
}

} // namespace vitrine::devices
