// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: b2 by Tom Seddon (github.com/tom-seddon/b2) @ 2cd8e53a8a, src/beeb/src/MC146818.cpp, GPL-3.0

#include "devices/rtc/mc146818/mc146818.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

constexpr int kMicrosecondsPerSecond = 1'000'000;
constexpr int kCrystalHz = 32'768;
// Register A says 244 microseconds ahead that an update is coming, and the update takes 1,984.
constexpr int kUpdateTicks = 65;
constexpr int kUpdateWarningTicks = kUpdateTicks + 8;

constexpr std::uint8_t kPeriodicFlag = 0x40;
constexpr std::uint8_t kAlarmFlag = 0x20;
constexpr std::uint8_t kUpdateFlag = 0x10;
constexpr std::uint8_t kInterruptFlag = 0x80;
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
  const std::uint8_t value = regs_[reg_];
  if (reg_ == kC) {
    regs_[kC] = 0;
  }
  return value;
}

void Mc146818::write(std::uint8_t value) {
  const std::uint8_t ro = read_only_mask(reg_);
  const std::uint8_t old = regs_[reg_];
  regs_[reg_] = static_cast<std::uint8_t>((old & ro) | (value & ~ro));
  if (reg_ == kA && (old & 0x60) == 0x60 && (value & 0x60) != 0x60) {
    crystal_ = kCrystalHz / 2;  // out of the divider's reset, the first update comes after half a second
  }
  if (reg_ == kB) {
    if ((value & 0x80) != 0) {  // SET stops an update and its interrupt
      regs_[kB] &= 0xEF;
      regs_[kA] &= 0x7F;
    }
    raise(0);
  }
}

// Sets flags of register C, and its IRQF when register B enables one that is set.
void Mc146818::raise(std::uint8_t flags) {
  regs_[kC] |= flags;
  const bool interrupts = (regs_[kC] & regs_[kB] & (kPeriodicFlag | kAlarmFlag | kUpdateFlag)) != 0;
  regs_[kC] = static_cast<std::uint8_t>((regs_[kC] & ~kInterruptFlag) | (interrupts ? kInterruptFlag : 0));
}

// An alarm register from C0h up matches everything.
bool Mc146818::alarm_matches() const {
  const auto matches = [this](std::size_t alarm, std::size_t time) {
    return (regs_[alarm] & 0xC0) == 0xC0 || regs_[alarm] == regs_[time];
  };
  return matches(1, kSeconds) && matches(3, kMinutes) && matches(5, kHours);
}

void Mc146818::advance(int microseconds) {
  if ((regs_[kA] & 0x60) == 0x60) {
    return;  // the divider is held in reset
  }
  std::int64_t total = fraction_ + static_cast<std::int64_t>(microseconds) * kCrystalHz;
  while (total >= kMicrosecondsPerSecond) {
    total -= kMicrosecondsPerSecond;
    crystal_tick();
  }
  fraction_ = static_cast<int>(total);
}

void Mc146818::crystal_tick() {
  ++crystal_;
  const int rate = regs_[kA] & 15;
  if (rate != 0) {
    // 122 microseconds and doubling, but the two fastest rates are 3.9 and 7.8 milliseconds.
    const int period = 1 << (rate < 3 ? rate + 6 : rate - 1);
    if ((crystal_ & (period - 1)) == 0) {
      raise(kPeriodicFlag);
    }
  }
  const bool set = (regs_[kB] & 0x80) != 0;
  if (crystal_ == kCrystalHz - kUpdateWarningTicks && !set) {
    regs_[kA] |= 0x80;
  }
  if (crystal_ < kCrystalHz) {
    return;
  }
  crystal_ = 0;
  regs_[kA] &= 0x7F;
  if (!set) {
    count_second();
    raise(static_cast<std::uint8_t>(kUpdateFlag | (alarm_matches() ? kAlarmFlag : 0)));
  }
}

void Mc146818::count_second() {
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
  ar.section("MC146818", 2, [&] {
    ar.sync_array("regs", std::span(regs_));
    ar.sync("reg", reg_);
    if (ar.section_version() >= 2) {
      ar.sync("crystal", crystal_);
      ar.sync("fraction", fraction_);
    } else {
      int counter = 0;  // the microseconds to the next second
      ar.sync("counter", counter);
      const std::int64_t elapsed = std::clamp(kMicrosecondsPerSecond - counter, 0, kMicrosecondsPerSecond - 1);
      crystal_ = static_cast<int>(elapsed * kCrystalHz / kMicrosecondsPerSecond);
      fraction_ = static_cast<int>(elapsed * kCrystalHz % kMicrosecondsPerSecond);
    }
  });
}

} // namespace vitrine::devices
