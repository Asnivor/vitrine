// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/k1801vm1/k1801vm1_timer.h"

namespace vitrine::devices {

namespace {
constexpr std::int64_t kPrescaler = 128;
constexpr std::uint16_t kUnusedControlBits = 0xFF00; // read as ones
} // namespace

void K1801Vm1Timer::power_on() {
  limit_ = 0;
  count_ = 0;
  control_ = 0;
  request_ = false;
  prescaled_ = 0;
}

void K1801Vm1Timer::bus_reset(std::int64_t clock) {
  catch_up(clock);
  control_ = 0;
}

std::uint16_t K1801Vm1Timer::count(std::int64_t clock) {
  catch_up(clock);
  return count_;
}

std::uint16_t K1801Vm1Timer::control(std::int64_t clock) {
  catch_up(clock);
  return static_cast<std::uint16_t>(kUnusedControlBits | control_);
}

void K1801Vm1Timer::set_limit(std::uint16_t value, std::int64_t clock) {
  catch_up(clock);
  limit_ = value;
}

// Any write to the control register also loads the counter.
void K1801Vm1Timer::set_control(std::uint16_t value, std::int64_t clock) {
  catch_up(clock);
  control_ = static_cast<std::uint8_t>(value & 0xFF);
  count_ = limit_;
  if (count_ == 0 && (control_ & kCapture) == 0) {
    reached_zero();
  }
}

void K1801Vm1Timer::catch_up(std::int64_t clock) {
  const std::int64_t target = clock / kPrescaler;
  if ((control_ & kRun) == 0) {
    prescaled_ = target;
    return;
  }
  while (prescaled_ < target) {
    ++prescaled_;
    tick();
  }
}

void K1801Vm1Timer::tick() {
  // The chip's SP pin is not driven on any machine here, so that clock never comes.
  if ((control_ & kRun) == 0 || (control_ & kExternalClock) != 0) {
    return;
  }
  std::int64_t mask = 0;
  if ((control_ & kDivideBy4) != 0) {
    mask |= 0x03;
  }
  if ((control_ & kDivideBy16) != 0) {
    mask = (mask << 4) | 0x0F;
  }
  if ((prescaled_ & mask) != 0) {
    return;
  }
  --count_;
  if (count_ == 0 && (control_ & kCapture) == 0) {
    reached_zero();
  }
}

// The counter leaves zero within a few clocks: it takes the limit again.
void K1801Vm1Timer::reached_zero() {
  if ((control_ & kMonitor) != 0) {
    if (request_) {
      control_ |= kElapsed;
    }
    request_ = true;
  }
  if ((control_ & kOneShot) != 0) {
    control_ &= static_cast<std::uint8_t>(~kRun);
  }
  count_ = limit_;
}

void K1801Vm1Timer::sync_state(emu::StateArchive& archive) {
  archive.section("k1801vm1_timer", 1, [&] {
    archive.sync("limit", limit_);
    archive.sync("count", count_);
    archive.sync("control", control_);
    archive.sync("request", request_);
    archive.sync("prescaled", prescaled_);
  });
}

} // namespace vitrine::devices
