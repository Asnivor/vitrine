// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/mos6530/mos6530.h"

#include <array>
#include <cstddef>

namespace vitrine::devices {
namespace {

constexpr std::uint8_t kTimerSelect = 0x04;    // A2: the timer and the flags, not the ports
constexpr std::uint8_t kTimerInterrupt = 0x08; // A3, on any access to the timer: its interrupt is on
constexpr std::uint8_t kWriteTimer = 0x10;     // A4, on the 6532 only: a write is to the timer, not the edge detector
constexpr std::uint8_t kReadFlags = 0x01;
constexpr std::uint8_t kEdgeRising = 0x01;
constexpr std::uint8_t kEdgeInterrupt = 0x02;
constexpr std::uint8_t kEdgePin = 0x80;
constexpr std::array<std::uint16_t, 4> kPeriods = {1, 8, 64, 1024};

} // namespace

void Mos6530::reset() {
  latch_a_ = 0;
  latch_b_ = 0;
  direction_a_ = 0;
  direction_b_ = 0;
  timer_irq_ = false;
  edge_irq_ = false;
  edge_rising_ = false;
  edge_flag_ = false;
  update_edge();
}

void Mos6530::tick() {
  wrapped_now_ = false;
  ++phase_;
  const bool period_over = phase_ >= period_;
  if (period_over) {
    phase_ = 0;
  }
  if (!period_over && !timer_flag_) {
    return;
  }
  --timer_;
  if (timer_ == 0xFF) {
    timer_flag_ = true;
    wrapped_now_ = true;
  }
}

std::uint8_t Mos6530::read_port(std::uint8_t address) const {
  switch (address & 3) {
  case 0:
    // Port A's pins are read as they are: an output that the machine pulls low reads low.
    return static_cast<std::uint8_t>(port_a() & pins_a_);
  case 1:
    return direction_a_;
  case 2:
    // Port B's outputs are read from the latch.
    return static_cast<std::uint8_t>((latch_b_ & direction_b_) | (pins_b_ & ~direction_b_));
  default:
    return direction_b_;
  }
}

std::uint8_t Mos6530::peek(std::uint8_t address) const {
  if ((address & kTimerSelect) == 0) {
    return read_port(address);
  }
  return (address & kReadFlags) != 0 ? flags() : timer_;
}

std::uint8_t Mos6530::read(std::uint8_t address) {
  const std::uint8_t value = peek(address);
  if ((address & kTimerSelect) == 0) {
    return value;
  }
  if ((address & kReadFlags) != 0) {
    edge_flag_ = false;
    return value;
  }
  timer_irq_ = (address & kTimerInterrupt) != 0;
  if (!wrapped_now_) {
    timer_flag_ = false;
  }
  return value;
}

void Mos6530::write(std::uint8_t address, std::uint8_t value) {
  if ((address & kTimerSelect) == 0) {
    switch (address & 3) {
    case 0:
      latch_a_ = value;
      update_edge();
      break;
    case 1:
      direction_a_ = value;
      update_edge();
      break;
    case 2:
      latch_b_ = value;
      break;
    default:
      direction_b_ = value;
      break;
    }
    return;
  }
  if (part_ == Part::Riot6532 && (address & kWriteTimer) == 0) {
    edge_rising_ = (address & kEdgeRising) != 0;
    edge_irq_ = (address & kEdgeInterrupt) != 0;
    return;
  }
  timer_ = value;
  period_ = kPeriods[static_cast<std::size_t>(address & 3)];
  phase_ = static_cast<std::uint16_t>(period_ - 1); // the next cycle takes one off
  timer_irq_ = (address & kTimerInterrupt) != 0;
  timer_flag_ = false;
}

void Mos6530::set_port_a(std::uint8_t pins) {
  pins_a_ = pins;
  update_edge();
}

void Mos6530::update_edge() {
  const bool level = (port_a() & pins_a_ & kEdgePin) != 0;
  if (part_ == Part::Riot6532 && level != pa7_ && level == edge_rising_) {
    edge_flag_ = true;
  }
  pa7_ = level;
}

void Mos6530::sync_state(emu::StateArchive& archive, const char* name) {
  archive.section(name, 1, [&] {
    archive.sync("latch_a", latch_a_);
    archive.sync("latch_b", latch_b_);
    archive.sync("direction_a", direction_a_);
    archive.sync("direction_b", direction_b_);
    archive.sync("pins_a", pins_a_);
    archive.sync("pins_b", pins_b_);
    archive.sync("timer", timer_);
    archive.sync("period", period_);
    archive.sync("phase", phase_);
    archive.sync("timer_flag", timer_flag_);
    archive.sync("timer_irq", timer_irq_);
    archive.sync("wrapped_now", wrapped_now_);
    archive.sync("pa7", pa7_);
    archive.sync("edge_rising", edge_rising_);
    archive.sync("edge_flag", edge_flag_);
    archive.sync("edge_irq", edge_irq_);
  });
}

} // namespace vitrine::devices
