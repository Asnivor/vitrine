// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The port is documented by MAME's Juku mouse (src/mame/ussr/jukumouse.cpp, BSD-3-Clause, Märt Põder).

#include "cores/juku/mouse.h"

#include <algorithm>

namespace vitrine::cores::juku {
namespace {

constexpr std::uint8_t kPresent = 0x80;
constexpr std::uint8_t kVerticalMoved = 0x20;
constexpr std::uint8_t kDown = 0x10;
constexpr std::uint8_t kHorizontalMoved = 0x08;
constexpr std::uint8_t kLeftwards = 0x04;
constexpr std::uint8_t kLeftButton = 0x02;
constexpr std::uint8_t kRightButton = 0x01;

constexpr int kMostSteps = 60; // waiting: a program that doesn't look loses the rest
constexpr int kCountsPerStep = 2;

} // namespace

Mouse::Mouse(emu::ControllerDefinition& controller)
    : left_button_(controller.add_button("Mouse Left", "Mouse")),
      right_button_(controller.add_button("Mouse Right", "Mouse")),
      horizontal_axis_(controller.add_axis("Mouse X", {-127, 127, 0}, "Mouse")),
      vertical_axis_(controller.add_axis("Mouse Y", {-127, 127, 0}, "Mouse")) {}

void Mouse::sample(const emu::InputFrame& input) {
  horizontal_ = std::clamp(horizontal_ + input.axis(horizontal_axis_) / kCountsPerStep, -kMostSteps, kMostSteps);
  vertical_ = std::clamp(vertical_ + input.axis(vertical_axis_) / kCountsPerStep, -kMostSteps, kMostSteps);
  buttons_ = static_cast<std::uint8_t>((input.pressed(left_button_) ? kLeftButton : 0) |
                                       (input.pressed(right_button_) ? kRightButton : 0));
}

bool Mouse::pending() const { return horizontal_ != 0 || vertical_ != 0 || buttons_ != buttons_read_; }

std::uint8_t Mouse::read() {
  int value = kPresent | buttons_;
  buttons_read_ = buttons_;
  if (horizontal_ != 0) {
    value |= kHorizontalMoved | (horizontal_ < 0 ? kLeftwards : 0);
    horizontal_ += horizontal_ < 0 ? 1 : -1;
  }
  if (vertical_ != 0) {
    value |= kVerticalMoved | (vertical_ > 0 ? kDown : 0);
    vertical_ += vertical_ < 0 ? 1 : -1;
  }
  return static_cast<std::uint8_t>(value);
}

void Mouse::reset() {
  horizontal_ = 0;
  vertical_ = 0;
  buttons_read_ = 0;
}

void Mouse::sync_state(emu::StateArchive& archive) {
  archive.section("mouse", 1, [&] {
    archive.sync("horizontal", horizontal_);
    archive.sync("vertical", vertical_);
    archive.sync("buttons", buttons_);
    archive.sync("buttons_read", buttons_read_);
  });
}

void Mouse::add_bindings(std::map<std::string, std::string>& bindings) {
  bindings["Mouse Left"] = "Mouse Left";
  bindings["Mouse Right"] = "Mouse Right";
}

} // namespace vitrine::cores::juku
