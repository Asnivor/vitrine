// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/serial_port.h"

#include <algorithm>

namespace vitrine::cores::ibmpc {
namespace {

// The crystal, 1.8432 MHz, in lowest terms against the master clock.
constexpr std::int64_t kNumerator = 8;
constexpr std::int64_t kDenominator = 109'375;
static_assert(kTicksPerSecond / kDenominator * kNumerator == 1'843'200);

} // namespace

void SerialPort::reset(std::int64_t time) {
  chip_.reset();
  clocks_ = time * kNumerator / kDenominator;
  if (mouse_) {
    mouse_->set_power(false, time);
  }
  update_lines(time);
}

void SerialPort::update(const emu::InputFrame& input) {
  if (mouse_) {
    mouse_->update(input);
  }
}

std::int64_t SerialPort::next_event() const { return mouse_ ? std::min(event_, mouse_->next_event()) : event_; }

void SerialPort::run_to(std::int64_t time) {
  const std::int64_t clocks = time * kNumerator / kDenominator;
  if (clocks > clocks_) {
    chip_.clock(clocks - clocks_);
    clocks_ = clocks;
  }
  std::uint8_t sent = 0;
  while (chip_.take_sent(sent)) {
    // Nothing listens: the mouse has no receiver.
  }
  if (mouse_ && mouse_->next_event() <= time) {
    if (const int value = mouse_->send(time); value >= 0) {
      const bool matched = chip_.divisor() == SerialMouse::kDivisor;
      chip_.receive(static_cast<std::uint8_t>(value), matched ? std::uint8_t{0} : devices::Ins8250::kFramingError);
    }
  }
  update_lines(time);
}

std::uint8_t SerialPort::read(int port, std::int64_t time) {
  run_to(time);
  const std::uint8_t value = chip_.read(port);
  update_lines(time);
  return value;
}

void SerialPort::write(int port, std::uint8_t value, std::int64_t time) {
  run_to(time);
  chip_.write(port, value);
  update_lines(time);
}

void SerialPort::update_lines(std::int64_t time) {
  if (mouse_) {
    mouse_->set_power(chip_.request_to_send() && chip_.data_terminal_ready(), time);
  }
  const std::int64_t clocks = chip_.next_event();
  constexpr std::int64_t kFar = kNever / kDenominator / 2;
  event_ = clocks >= kFar ? kNever : (clocks_ + clocks) * kDenominator / kNumerator + 1;
}

void SerialPort::sync_state(emu::StateArchive& archive) {
  archive.sync("serial_event", event_);
  archive.sync("serial_clocks", clocks_);
  chip_.sync_state(archive);
  if (mouse_) {
    mouse_->sync_state(archive);
  }
}

} // namespace vitrine::cores::ibmpc
