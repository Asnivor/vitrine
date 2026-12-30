// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/amx_cpc_mouse/amx_cpc_mouse.h"

#include <algorithm>

namespace vitrine::devices {

void AmxCpcMouse::move(int x, int y, bool left, bool middle, bool right) {
  constexpr std::int32_t kMostSteps = 1024; // a program that never reads it doesn't save up more
  steps_x_ = std::clamp(steps_x_ + x, -kMostSteps, kMostSteps);
  steps_y_ = std::clamp(steps_y_ + y, -kMostSteps, kMostSteps);
  left_ = left;
  middle_ = middle;
  right_ = right;
}

void AmxCpcMouse::select(bool selected) {
  if (selected == selected_) {
    return;
  }
  selected_ = selected;
  const auto step = [](std::int32_t steps) { return static_cast<std::int8_t>(std::clamp<std::int32_t>(steps, -1, 1)); };
  if (selected) {
    shown_x_ = step(steps_x_);
    shown_y_ = step(steps_y_);
  } else {
    steps_x_ -= shown_x_;
    steps_y_ -= shown_y_;
    shown_x_ = shown_y_ = 0;
  }
}

std::uint8_t AmxCpcMouse::pins() const {
  const int held = (shown_y_ < 0 ? 0x01 : 0) | (shown_y_ > 0 ? 0x02 : 0) | (shown_x_ < 0 ? 0x04 : 0) |
                   (shown_x_ > 0 ? 0x08 : 0) | (right_ ? 0x10 : 0) | (left_ ? 0x20 : 0) | (middle_ ? 0x40 : 0);
  return static_cast<std::uint8_t>(~held);
}

void AmxCpcMouse::sync_state(emu::StateArchive& archive) {
  archive.section("amx_cpc_mouse", 1, [&] {
    archive.sync("steps_x", steps_x_);
    archive.sync("steps_y", steps_y_);
    archive.sync("shown_x", shown_x_);
    archive.sync("shown_y", shown_y_);
    archive.sync("selected", selected_);
    archive.sync("left", left_);
    archive.sync("middle", middle_);
    archive.sync("right", right_);
  });
}

} // namespace vitrine::devices
