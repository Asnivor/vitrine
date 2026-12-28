// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder, AJR
// Derived from: MAME @ db241df3f0 src/devices/machine/i8155.cpp and i8155.h (the registers, and the timer's halves)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/io/i8155/i8155.h"

#include <algorithm>
#include <span>

namespace vitrine::devices {
namespace {

constexpr std::uint8_t kPulse = 0x80;  // the output is low for the last clock, not for half of them
constexpr std::uint8_t kRepeat = 0x40; // the count starts again by itself
constexpr std::uint8_t kModeBits = kPulse | kRepeat;
constexpr std::uint8_t kTimerFlag = 0x40;

} // namespace

void I8155::reset(std::int64_t now) {
  latches_.fill(0);
  command_ = 0;
  running_ = false;
  stops_at_end_ = false;
  reload_ = false;
  ended_ = false;
  started_ = now;
}

int I8155::count(std::int64_t now) const {
  if (!running_) {
    return loaded_ & 0x3FFF;
  }
  // It counts down in twos, twice over.
  const auto elapsed = static_cast<int>(now - started_);
  const bool second = elapsed >= first_half();
  const int remaining = (second ? length_ : first_half()) - elapsed;
  return std::min((remaining + 1) * 2, length_ & 0x3FFE) | (second ? 0 : 1);
}

std::uint8_t I8155::read(int reg, std::int64_t now, const Inputs& inputs) {
  run_to(now);
  switch (reg & 7) {
  case kCommand: {
    const auto status = static_cast<std::uint8_t>(ended_ ? kTimerFlag : 0);
    ended_ = false;
    return status;
  }
  case kPortA: return (command_ & kAOut) != 0 ? latches_[0] : inputs.a;
  case kPortB: return (command_ & kBOut) != 0 ? latches_[1] : inputs.b;
  case kPortC: return static_cast<std::uint8_t>(((command_ & kCMode) == kCOut ? latches_[2] : inputs.c) | 0xC0);
  case kTimerLow: return static_cast<std::uint8_t>(count(now) & 0xFF);
  case kTimerHigh: return static_cast<std::uint8_t>((count(now) >> 8 & 0x3F) | (loaded_ >> 8 & kModeBits));
  default: return 0xFF;
  }
}

void I8155::write(int reg, std::uint8_t value, std::int64_t now) {
  run_to(now);
  switch (reg & 7) {
  case kCommand:
    command_ = value;
    timer_command(value >> 6, now);
    break;
  case kPortA:
  case kPortB:
  case kPortC: latches_[static_cast<std::size_t>((reg & 7) - kPortA)] = value; break;
  case kTimerLow: loaded_ = static_cast<std::uint16_t>((loaded_ & 0xFF00) | value); break;
  case kTimerHigh: loaded_ = static_cast<std::uint16_t>((loaded_ & 0x00FF) | (value << 8)); break;
  default: break;
  }
}

void I8155::timer_command(int command, std::int64_t now) {
  switch (command) {
  case 1: running_ = false; break;
  case 2: stops_at_end_ = true; break;
  case 3:
    if (running_) {
      reload_ = true;
    } else {
      load(now);
    }
    break;
  default: break;
  }
}

void I8155::load(std::int64_t now) {
  constexpr int kShortest = 2;
  length_ = loaded_ & 0x3FFF;
  mode_ = static_cast<std::uint8_t>(loaded_ >> 8 & kModeBits);
  running_ = length_ >= kShortest;
  stops_at_end_ = false;
  reload_ = false;
  started_ = now;
}

void I8155::run_to(std::int64_t now) {
  while (running_ && now - started_ >= length_) {
    ended_ = true;
    if (reload_) {
      load(started_ + length_);
    } else if ((mode_ & kRepeat) == 0 || stops_at_end_) {
      running_ = false;
    } else {
      started_ += (now - started_) / length_ * length_;
    }
  }
}

bool I8155::timer_output(std::int64_t now) const {
  if (!running_) {
    return true;
  }
  const std::int64_t elapsed = now - started_;
  return (mode_ & kPulse) != 0 ? elapsed < length_ - 1 : elapsed < first_half();
}

std::int64_t I8155::next_edge(std::int64_t now) const {
  if (!running_) {
    return INT64_MAX;
  }
  const int falls = (mode_ & kPulse) != 0 ? length_ - 1 : first_half();
  return started_ + (now - started_ < falls ? falls : length_);
}

void I8155::sync_state(emu::StateArchive& archive) {
  archive.section("i8155", 1, [&] {
    archive.sync_array("latches", std::span(latches_));
    archive.sync("command", command_);
    archive.sync("loaded", loaded_);
    archive.sync("length", length_);
    archive.sync("mode", mode_);
    archive.sync("running", running_);
    archive.sync("stops_at_end", stops_at_end_);
    archive.sync("reload", reload_);
    archive.sync("ended", ended_);
    archive.sync("started", started_);
  });
}

} // namespace vitrine::devices
