// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/kc87/plotter.h"

#include <algorithm>
#include <cstdio>
#include <string_view>

namespace vitrine::cores::kc87 {
namespace {

// The user port's lines (the plotter's lead, as the KC 87's Plotter-BASIC manual wires it).
constexpr std::uint8_t kForwards = 0x01;
constexpr std::uint8_t kAlongY = 0x02;
constexpr std::uint8_t kStep = 0x04;
constexpr std::uint8_t kPen = 0x80;

// The bed, in steps, and HP-GL's units (0.025 mm) in one.
constexpr int kWidth = 2550;
constexpr int kHeight = 1800;
constexpr int kUnitsPerStep = 4;

} // namespace

void Plotter::reset() {
  value_ = 0;
  pen_down_ = false;
  x_ = 0;
  y_ = 0;
  dx_ = 0;
  dy_ = 0;
  stroke_ = false;
}

void Plotter::write(std::uint8_t value) {
  const auto changed = static_cast<std::uint8_t>(value ^ value_);
  value_ = value;
  if ((changed & kPen) != 0) {
    finish_stroke();
    pen_down_ = (value & kPen) != 0;
    if (pen_down_) {
      // a dot, or the start of a line
      send("PD;");
    }
  }
  if ((changed & value & kStep) != 0) {
    const int direction = (value & kForwards) != 0 ? 1 : -1;
    if ((value & kAlongY) != 0) {
      step(0, direction);
    } else {
      step(direction, 0);
    }
  }
}

void Plotter::step(int dx, int dy) {
  if (stroke_ && (dx != dx_ || dy != dy_)) {
    finish_stroke();
  }
  dx_ = dx;
  dy_ = dy;
  stroke_ = true;
  moved_ = true;
  x_ = std::clamp(x_ + dx, 0, kWidth - 1);
  y_ = std::clamp(y_ + dy, 0, kHeight - 1);
}

void Plotter::finish_stroke() {
  if (!stroke_) {
    return;
  }
  stroke_ = false;
  char command[32];
  std::snprintf(command, sizeof command, "%s%d,%d;", pen_down_ ? "PD" : "PU", x_ * kUnitsPerStep, y_ * kUnitsPerStep);
  send(command);
}

void Plotter::end_frame() {
  if (!moved_) {
    finish_stroke();
  }
  moved_ = false;
}

void Plotter::send(const char* command) {
  if (!started_) {
    started_ = true;
    send("IN;SP1;\n");
  }
  const std::string_view text(command);
  if (sent_.size() + text.size() <= kRoom) {
    sent_.insert(sent_.end(), text.begin(), text.end());
  }
}

void Plotter::sync_state(emu::StateArchive& archive) {
  archive.section("kc87_plotter", 1, [&] {
    archive.sync("value", value_);
    archive.sync("pen_down", pen_down_);
    archive.sync("x", x_);
    archive.sync("y", y_);
    archive.sync("dx", dx_);
    archive.sync("dy", dy_);
    archive.sync("stroke", stroke_);
    archive.sync("moved", moved_);
    archive.sync("started", started_);
  });
}

} // namespace vitrine::cores::kc87
