// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/tms9901/tms9901.h"

namespace vitrine::devices {
namespace {

constexpr int kLastTimerBit = 14;
constexpr int kStatusBit = 15;
constexpr int kFirstSharedPort = 7; // with interrupt 15, and so on to port 15 with interrupt 7
constexpr int kSharedPins = 22;     // a port's number and its interrupt's add up to this
constexpr int kCountMask = 0x3FFF;

void set_bit(std::uint16_t& word, int bit, bool level) {
  const unsigned mask = 1U << bit;
  word = static_cast<std::uint16_t>(level ? word | mask : word & ~mask);
}

} // namespace

void Tms9901::reset(std::int64_t time) {
  masks_ = 0;
  outputs_ = 0;
  levels_ = 0;
  clock_mode_ = false;
  timer_request_ = false;
  interval_ = 0;
  count_ = 0;
  latched_ = 0;
  tick_ = time / kDivider;
}

void Tms9901::set_interrupt_pin(int number, bool high) { set_bit(interrupt_pins_, number, high); }
void Tms9901::set_port_pin(int number, bool high) { set_bit(port_pins_, number, high); }

// The timer, once it is set, has interrupt 3 for itself.
unsigned Tms9901::requests() const {
  unsigned result = static_cast<std::uint16_t>(~interrupt_pins_) & 0xFFFEU;
  if (interval_ != 0) {
    result &= ~(1U << kTimerInterrupt);
    result |= timer_request_ ? 1U << kTimerInterrupt : 0U;
  }
  return result;
}

bool Tms9901::port_pin(int number) const {
  const bool outside = number >= kFirstSharedPort ? (interrupt_pins_ >> (kSharedPins - number) & 1) != 0
                                                  : (port_pins_ >> number & 1) != 0;
  return port(number, outside);
}

bool Tms9901::read(int bit, std::int64_t time) {
  advance(time);
  bit &= kBits - 1;
  if (bit >= kFirstPort) {
    return port_pin(bit - kFirstPort);
  }
  if (bit == 0) {
    return clock_mode_;
  }
  if (!clock_mode_) {
    return bit >= kFirstSharedPort ? port_pin(kSharedPins - bit) : (interrupt_pins_ >> bit & 1) != 0;
  }
  return bit == kStatusBit ? !interrupt() : (latched_ >> (bit - 1) & 1) != 0;
}

void Tms9901::write(int bit, bool level, std::int64_t time) {
  advance(time);
  bit &= kBits - 1;
  if (bit >= kFirstPort) {
    clock_mode_ = false;
    set_bit(outputs_, bit - kFirstPort, true);
    set_bit(levels_, bit - kFirstPort, level);
    return;
  }
  if (bit == 0) {
    if (level && !clock_mode_) {
      latched_ = count_;
    }
    clock_mode_ = level;
    return;
  }
  if (!clock_mode_) {
    set_bit(masks_, bit, level);
    if (bit == kTimerInterrupt) {
      timer_request_ = false;
    }
    return;
  }
  if (bit <= kLastTimerBit) {
    set_bit(interval_, bit - 1, level);
    count_ = interval_;
  } else if (!level) {
    reset(time);
  }
}

// It counts down to nothing, asks, and starts again. With no interval it only counts.
void Tms9901::advance(std::int64_t time) {
  const std::int64_t now = time / kDivider;
  const std::int64_t elapsed = now - tick_;
  tick_ = now;
  if (elapsed <= 0) {
    return;
  }
  if (interval_ == 0) {
    count_ = static_cast<std::uint16_t>((count_ - elapsed) & kCountMask);
  } else if (elapsed >= count_) {
    timer_request_ = true;
    count_ = static_cast<std::uint16_t>(interval_ - (elapsed - count_) % interval_);
  } else {
    count_ = static_cast<std::uint16_t>(count_ - elapsed);
  }
}

void Tms9901::sync_state(emu::StateArchive& archive, const std::string& name) {
  archive.section(name, 1, [&] {
    archive.sync("interrupt_pins", interrupt_pins_);
    archive.sync("port_pins", port_pins_);
    archive.sync("masks", masks_);
    archive.sync("outputs", outputs_);
    archive.sync("levels", levels_);
    archive.sync("clock_mode", clock_mode_);
    archive.sync("timer_request", timer_request_);
    archive.sync("interval", interval_);
    archive.sync("count", count_);
    archive.sync("latched", latched_);
    archive.sync("tick", tick_);
  });
}

} // namespace vitrine::devices
