// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/serial_mouse.h"

#include <algorithm>

namespace vitrine::cores::ibmpc {
namespace {

// A start bit, seven of data and a stop bit.
constexpr std::int64_t kCharacterTime = kTicksPerSecond * 9 / 1200;
constexpr std::int64_t kStartTime = kTicksPerSecond * 14 / 1000;
constexpr int kMost = 127;

} // namespace

SerialMouse::SerialMouse(emu::ControllerDefinition& controller, std::int64_t pause)
    : pause_(pause), left_(controller.add_button("Mouse Left", "Mouse")),
      right_(controller.add_button("Mouse Right", "Mouse")),
      axis_x_(controller.add_axis("Mouse X", {-kMost, kMost, 0}, "Mouse")),
      axis_y_(controller.add_axis("Mouse Y", {-kMost, kMost, 0}, "Mouse")) {}

void SerialMouse::update(const emu::InputFrame& input) {
  if (!powered_) {
    return;
  }
  x_ += input.axis(axis_x_);
  y_ += input.axis(axis_y_);
  buttons_ = (input.pressed(left_) ? 0x20 : 0) | (input.pressed(right_) ? 0x10 : 0);
  if (next_event_ == kNever && has_news()) {
    next_event_ = 0; // at once
  }
}

void SerialMouse::set_power(bool on, std::int64_t time) {
  if (on == powered_) {
    return;
  }
  powered_ = on;
  x_ = 0;
  y_ = 0;
  reported_ = buttons_;
  left_to_send_ = 0;
  next_event_ = kNever;
  if (on) {
    packet_.back() = 'M';
    left_to_send_ = 1;
    next_event_ = time + kStartTime;
  }
}

int SerialMouse::send(std::int64_t time) {
  if (time < next_event_) {
    return -1;
  }
  int value = -1;
  if (left_to_send_ != 0) {
    value = packet_[packet_.size() - static_cast<std::size_t>(left_to_send_)];
    --left_to_send_;
  }
  const bool ended = value >= 0 && left_to_send_ == 0;
  if (left_to_send_ == 0) {
    if (!has_news()) {
      next_event_ = kNever;
      return value;
    }
    const int x = std::clamp(x_, -kMost, kMost);
    const int y = std::clamp(y_, -kMost, kMost);
    x_ -= x;
    y_ -= y;
    reported_ = buttons_;
    packet_[0] = static_cast<std::uint8_t>(0x40 | buttons_ | (y >> 4 & 0x0C) | (x >> 6 & 0x03));
    packet_[1] = static_cast<std::uint8_t>(x & 0x3F);
    packet_[2] = static_cast<std::uint8_t>(y & 0x3F);
    left_to_send_ = static_cast<int>(packet_.size());
  }
  next_event_ = time + kCharacterTime + (ended ? pause_ : 0);
  return value;
}

void SerialMouse::sync_state(emu::StateArchive& archive) {
  archive.section("serial_mouse", 1, [&] {
    archive.sync("x", x_);
    archive.sync("y", y_);
    archive.sync("buttons", buttons_);
    archive.sync("reported", reported_);
    archive.sync("powered", powered_);
    archive.sync_array("packet", std::span(packet_));
    archive.sync("left_to_send", left_to_send_);
    archive.sync("next_event", next_event_);
  });
}

} // namespace vitrine::cores::ibmpc
