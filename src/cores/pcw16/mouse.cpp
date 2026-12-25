// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pcw16/mouse.h"

#include <algorithm>

namespace vitrine::cores::pcw16 {

namespace {

constexpr int kMost = 127;
constexpr std::uint8_t kRight = 0x01;
constexpr std::uint8_t kMiddle = 0x02;
constexpr std::uint8_t kLeft = 0x04;
constexpr std::uint8_t kSync = 0x80;

std::uint8_t movement(int& value) {
  const int part = std::clamp(value, -kMost, kMost);
  value -= part;
  return static_cast<std::uint8_t>(part);
}

} // namespace

SerialMouse::SerialMouse(emu::ControllerDefinition& controller)
    : left_(controller.add_button("Mouse Left", "Mouse")), middle_(controller.add_button("Mouse Middle", "Mouse")),
      right_(controller.add_button("Mouse Right", "Mouse")),
      axis_x_(controller.add_axis("Mouse X", {-kMost, kMost, 0}, "Mouse")),
      axis_y_(controller.add_axis("Mouse Y", {-kMost, kMost, 0}, "Mouse")) {}

void SerialMouse::reset() {
  x_ = 0;
  y_ = 0;
  reported_ = buttons_;
  sending_ = 0;
}

void SerialMouse::update(const emu::InputFrame& input) {
  x_ += input.axis(axis_x_);
  y_ -= input.axis(axis_y_); // up is positive
  buttons_ = static_cast<std::uint8_t>((input.pressed(left_) ? kLeft : 0) | (input.pressed(middle_) ? kMiddle : 0) |
                                       (input.pressed(right_) ? kRight : 0));
}

std::optional<std::uint8_t> SerialMouse::take() {
  if (sending_ == 0) {
    if (x_ == 0 && y_ == 0 && buttons_ == reported_) {
      return std::nullopt;
    }
    reported_ = buttons_;
    sending_ = 1;
    return static_cast<std::uint8_t>(kSync | (~buttons_ & (kLeft | kMiddle | kRight)));
  }
  int& value = (sending_ & 1) != 0 ? x_ : y_;
  sending_ = (sending_ + 1) % kPacket;
  return movement(value);
}

void SerialMouse::sync_state(emu::StateArchive& archive) {
  archive.section("mouse", 1, [&] {
    archive.sync("x", x_);
    archive.sync("y", y_);
    archive.sync("buttons", buttons_);
    archive.sync("reported", reported_);
    archive.sync("sending", sending_);
  });
}

} // namespace vitrine::cores::pcw16
