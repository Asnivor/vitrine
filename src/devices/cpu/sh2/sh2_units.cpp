// SPDX-License-Identifier: GPL-3.0-only AND GPL-3.0-or-later
// Copyright (C) jsgroth and contributors (the files name no authors)
// Derived from: jgenesis @ 0c8b052428 cpu/sh2-emu/src/{divu,frt,wdt,sci}.rs (times and flags)
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/sh2/sh2_units.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

#include "common/least.h"

namespace vitrine::devices {

// ---- the divider ----

std::uint32_t Sh2Divider::read(std::uint32_t offset) const {
  switch (offset & 0x1C) {
  case 0x00:
    return divisor_;
  case 0x08:
    return (wants_interrupt_ ? 2U : 0U) | (overflow_ ? 1U : 0U);
  case 0x0C:
    return vector_;
  case 0x10:
  case 0x18:
    return high_;
  default: // 04h, 14h, 1Ch
    return low_;
  }
}

void Sh2Divider::write(std::uint32_t offset, std::uint32_t value, std::int64_t time) {
  switch (offset & 0x1C) {
  case 0x00:
    divisor_ = value;
    break;
  case 0x04: // 32 bits by 32
    divide(static_cast<std::int32_t>(value), time);
    break;
  case 0x08:
    wants_interrupt_ = (value & 2) != 0;
    overflow_ = (value & 1) != 0;
    break;
  case 0x0C:
    vector_ = value & 0xFFFF;
    break;
  case 0x10:
  case 0x18:
    high_ = value;
    break;
  default:
    divide(static_cast<std::int64_t>(std::uint64_t{high_} << 32 | value), time);
    break;
  }
}

void Sh2Divider::divide(std::int64_t dividend, std::int64_t time) {
  constexpr int kClocks = 39;
  constexpr int kOverflowClocks = 6;
  constexpr std::int64_t kMost = std::numeric_limits<std::int32_t>::max();
  constexpr std::int64_t kLeast = std::numeric_limits<std::int32_t>::min();
  const std::int64_t divisor = static_cast<std::int32_t>(divisor_);
  // The least number of 64 bits by -1 is too much for the PC's division too.
  const bool too_much = divisor == 0 || (divisor == -1 && dividend == std::numeric_limits<std::int64_t>::min());
  const std::int64_t quotient = too_much ? 0 : dividend / divisor;
  if (too_much || quotient > kMost || quotient < kLeast) {
    overflow_ = true;
    low_ = (dividend < 0) != (divisor < 0) ? 0x80000000U : 0x7FFFFFFFU;
    if (!too_much) {
      high_ = static_cast<std::uint32_t>(dividend % divisor);
    }
    ready_ = time + kOverflowClocks;
    return;
  }
  low_ = static_cast<std::uint32_t>(quotient);
  high_ = static_cast<std::uint32_t>(dividend % divisor);
  ready_ = time + kClocks;
}

void Sh2Divider::sync_state(emu::StateArchive& archive) {
  archive.section("divider", 1, [&] {
    archive.sync("divisor", divisor_);
    archive.sync("high", high_);
    archive.sync("low", low_);
    archive.sync("vector", vector_);
    archive.sync("overflow", overflow_);
    archive.sync("wants_interrupt", wants_interrupt_);
    archive.sync("ready", ready_);
  });
}

// ---- the free-running timer ----

void Sh2FreeTimer::reset(std::int64_t time) {
  *this = {};
  reached_ = time;
}

int Sh2FreeTimer::period() const {
  constexpr std::array<int, 4> kPeriods = {8, 32, 128, 0}; // the last is a pin's clock
  return kPeriods[control_ & 3];
}

// From the count to the moment at which it leaves `value`: that is when a match shows.
std::uint32_t Sh2FreeTimer::steps_to(std::uint32_t value) const { return ((value - count_) & 0xFFFF) + 1; }

std::uint32_t Sh2FreeTimer::steps_to_next() const {
  return least(steps_to(match_a_), steps_to(match_b_), steps_to(0xFFFF));
}

void Sh2FreeTimer::run_to(std::int64_t time) {
  const int each = period();
  if (each == 0) {
    reached_ = time;
    return;
  }
  std::int64_t steps = (time - reached_) / each;
  reached_ += steps * each;
  while (steps > 0) {
    const std::uint32_t next = steps_to_next();
    if (steps < static_cast<std::int64_t>(next)) {
      count_ = static_cast<std::uint16_t>(count_ + steps);
      return;
    }
    steps -= next;
    const bool a = next == steps_to(match_a_);
    if (next == steps_to(match_b_)) {
      status_ |= 0x04;
    }
    if (next == steps_to(0xFFFF)) {
      status_ |= 0x02;
    }
    count_ = static_cast<std::uint16_t>(count_ + next);
    if (a) {
      status_ |= 0x08;
      if ((status_ & 0x01) != 0) {
        count_ = 0;
      }
    }
  }
}

std::int64_t Sh2FreeTimer::due() const {
  return (enabled_ & 0x0E) == 0 ? kSh2Never : next_flag();
}

std::int64_t Sh2FreeTimer::next_flag() const {
  return period() == 0 ? kSh2Never : reached_ + static_cast<std::int64_t>(steps_to_next()) * period();
}

void Sh2FreeTimer::capture(std::int64_t time) {
  run_to(time);
  captured_ = count_;
  status_ |= 0x80;
}

std::uint8_t Sh2FreeTimer::read(std::uint32_t offset, std::int64_t time) {
  run_to(time);
  const std::uint16_t match = (outputs_ & 0x10) != 0 ? match_b_ : match_a_;
  switch (offset) {
  case 0:
    return enabled_ | 0x01;
  case 1:
    return status_;
  case 2:
    held_ = static_cast<std::uint8_t>(count_);
    return static_cast<std::uint8_t>(count_ >> 8);
  case 3:
    return held_;
  case 4:
    return static_cast<std::uint8_t>(match >> 8);
  case 5:
    return static_cast<std::uint8_t>(match);
  case 6:
    return control_;
  case 7:
    return outputs_ | 0xE0;
  case 8:
    held_ = static_cast<std::uint8_t>(captured_);
    return static_cast<std::uint8_t>(captured_ >> 8);
  case 9:
    return held_;
  default:
    return 0;
  }
}

void Sh2FreeTimer::write(std::uint32_t offset, std::uint8_t value, std::int64_t time) {
  run_to(time);
  const auto word = static_cast<std::uint16_t>(held_ << 8 | value);
  switch (offset) {
  case 0:
    enabled_ = value & 0x8E;
    break;
  case 1: // the flags can only be cleared
    status_ = static_cast<std::uint8_t>((status_ & value & 0x8E) | (value & 0x01));
    break;
  case 2:
  case 4:
    held_ = value;
    break;
  case 3:
    count_ = word;
    break;
  case 5:
    ((outputs_ & 0x10) != 0 ? match_b_ : match_a_) = word;
    break;
  case 6:
    control_ = value & 0x83;
    break;
  case 7:
    outputs_ = value & 0x13;
    break;
  default:
    break;
  }
}

void Sh2FreeTimer::sync_state(emu::StateArchive& archive) {
  archive.section("free_timer", 1, [&] {
    archive.sync("reached", reached_);
    archive.sync("count", count_);
    archive.sync("match_a", match_a_);
    archive.sync("match_b", match_b_);
    archive.sync("captured", captured_);
    archive.sync("enabled", enabled_);
    archive.sync("status", status_);
    archive.sync("control", control_);
    archive.sync("outputs", outputs_);
    archive.sync("held", held_);
  });
}

// ---- the watchdog ----

void Sh2Watchdog::reset(std::int64_t time) {
  *this = {};
  reached_ = time;
}

int Sh2Watchdog::shift() const {
  constexpr std::array<int, 8> kShifts = {1, 6, 7, 8, 9, 10, 12, 13};
  return kShifts[control_ & 7];
}

void Sh2Watchdog::run_to(std::int64_t time) {
  if ((control_ & 0x20) == 0) {
    reached_ = time;
    return;
  }
  const std::int64_t steps = (time - reached_) >> shift();
  reached_ += steps << shift();
  if (count_ + steps > 0xFF) {
    control_ |= 0x80;
  }
  count_ = static_cast<std::uint8_t>(count_ + steps);
}

std::int64_t Sh2Watchdog::due() const {
  return (control_ & 0xE0) == 0x20 ? reached_ + (std::int64_t{0x100 - count_} << shift()) : kSh2Never;
}

std::uint8_t Sh2Watchdog::read(std::uint32_t offset, std::int64_t time) {
  run_to(time);
  switch (offset) {
  case 0:
    return control_ | 0x18;
  case 1:
    return count_;
  case 3:
    return reset_ | 0x1F;
  default:
    return 0xFF;
  }
}

// By words, whose upper byte says which register is meant.
void Sh2Watchdog::write(std::uint32_t offset, std::uint16_t value, std::int64_t time) {
  constexpr unsigned kControl = 0xA5;
  constexpr unsigned kCount = 0x5A;
  run_to(time);
  const unsigned key = value >> 8;
  const auto low = static_cast<std::uint8_t>(value);
  if (offset == 0 && key == kControl) {
    control_ = static_cast<std::uint8_t>((control_ & low & 0x80) | (low & 0x67));
    if ((control_ & 0x20) == 0) {
      count_ = 0;
    }
  } else if (offset == 0 && key == kCount) {
    count_ = low;
  } else if (offset == 2 && key == kControl) {
    reset_ &= static_cast<std::uint8_t>(low | 0x60);
  } else if (offset == 2 && key == kCount) {
    reset_ = static_cast<std::uint8_t>((reset_ & 0x80) | (low & 0x60));
  }
}

void Sh2Watchdog::sync_state(emu::StateArchive& archive) {
  archive.section("watchdog", 1, [&] {
    archive.sync("reached", reached_);
    archive.sync("count", count_);
    archive.sync("control", control_);
    archive.sync("reset", reset_);
  });
}

// ---- the serial line ----

void Sh2Serial::reset() { *this = {}; }

std::uint8_t Sh2Serial::read(std::uint32_t offset) const {
  switch (offset) {
  case 0:
    return mode_;
  case 1:
    return rate_;
  case 2:
    return control_;
  case 3:
    return out_;
  case 4:
    return status_;
  case 5:
    return in_;
  default:
    return 0;
  }
}

void Sh2Serial::write(std::uint32_t offset, std::uint8_t value, std::int64_t time) {
  switch (offset) {
  case 0:
    mode_ = value;
    break;
  case 1:
    rate_ = value;
    break;
  case 2:
    control_ = value;
    if ((control_ & 0x20) == 0) {
      status_ |= 0x84;
      done_ = kSh2Never;
    }
    break;
  case 3:
    out_ = value;
    break;
  case 4: { // the flags can only be cleared
    status_ = static_cast<std::uint8_t>((status_ & (value | 0x06)) | (value & 0x01));
    start(time);
    break;
  }
  default:
    break;
  }
}

void Sh2Serial::start(std::int64_t time) {
  if ((control_ & 0x20) == 0 || (status_ & 0x80) != 0 || done_ != kSh2Never) {
    return;
  }
  const bool clocked = (mode_ & 0x80) != 0;
  constexpr int kClockedBits = 8;
  constexpr int kPlainBits = 10; // with the start and the stop
  const std::int64_t bit = std::int64_t{clocked ? 4 : 32} << (2 * (mode_ & 3));
  shifting_ = out_;
  status_ = static_cast<std::uint8_t>((status_ | 0x80) & ~0x04);
  done_ = time + bit * (rate_ + 1) * (clocked ? kClockedBits : kPlainBits);
}

bool Sh2Serial::take_sent(std::int64_t time, std::uint8_t& value) {
  if (done_ > time) {
    return false;
  }
  value = shifting_;
  const std::int64_t end = done_;
  done_ = kSh2Never;
  start(end);
  if (done_ == kSh2Never) {
    status_ |= 0x04;
  }
  return true;
}

void Sh2Serial::receive(std::uint8_t value) {
  if ((control_ & 0x10) == 0) {
    return;
  }
  if ((status_ & 0x40) != 0) {
    status_ |= 0x20; // the one before wasn't taken
    return;
  }
  in_ = value;
  status_ |= 0x40;
}

void Sh2Serial::sync_state(emu::StateArchive& archive) {
  archive.section("serial", 1, [&] {
    archive.sync("mode", mode_);
    archive.sync("rate", rate_);
    archive.sync("control", control_);
    archive.sync("out", out_);
    archive.sync("shifting", shifting_);
    archive.sync("status", status_);
    archive.sync("in", in_);
    archive.sync("done", done_);
  });
}

} // namespace vitrine::devices
