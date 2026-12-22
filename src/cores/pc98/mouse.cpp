// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pc98/mouse.h"

#include "cores/pc98/clock.h"

#include <algorithm>

namespace vitrine::cores::pc98 {
namespace {

// Port C.
constexpr int kLatch = 0x80;
constexpr int kVertical = 0x40;
constexpr int kHighNibble = 0x20;
constexpr int kInterruptOff = 0x10;
// Port A's buttons, 0 when pressed. Bit 6 reads 1.
constexpr int kLeft = 0x80;
constexpr int kRight = 0x20;

// A and B in, C's low half in and high half out.
constexpr std::uint8_t kPortMode = 0x93;
constexpr int kControl = 3;

constexpr std::int64_t kTimerPeriod = kTicksPerSecond / 120;
// The movement of a frame is spread over a little less than one.
constexpr std::int64_t kSpread = kTicksPerSecond / 60;

} // namespace

Mouse::Mouse(emu::ControllerDefinition& controller, int port_b, int port_c)
    : port_b_(port_b), port_c_(port_c),
      buttons_{controller.add_button("Mouse Left", "Mouse"), controller.add_button("Mouse Right", "Mouse")},
      axes_{controller.add_axis("Mouse X", {-127, 127, 0}, "Mouse"),
            controller.add_axis("Mouse Y", {-127, 127, 0}, "Mouse")} {}

void Mouse::reset(std::int64_t time) {
  time_ = time;
  moving_.fill(0);
  moved_.fill(0);
  counters_.fill(0);
  latched_.fill(0);
  rate_ = 0;
  control_ = 0xF0;
  next_event_ = INT64_MAX;
  ports_.reset();
  ports_.write(kControl, kPortMode);
  ports_.write(2, 0xF0);
}

void Mouse::update(const emu::InputFrame& input, std::int64_t time) {
  move(time + kSpread);
  pressed_ = static_cast<std::uint8_t>((input.pressed(buttons_[0]) ? kLeft : 0) |
                                       (input.pressed(buttons_[1]) ? kRight : 0));
  moving_ = {input.axis(axes_[0]), input.axis(axes_[1])};
  moved_.fill(0);
  frame_time_ = time;
}

void Mouse::move(std::int64_t time) {
  const std::int64_t passed = std::clamp<std::int64_t>(time - frame_time_, 0, kSpread);
  for (std::size_t axis = 0; axis < moving_.size(); ++axis) {
    const auto reached = static_cast<int>(moving_[axis] * passed / kSpread);
    counters_[axis] = std::clamp(counters_[axis] + reached - moved_[axis], -4096, 4096);
    moved_[axis] = reached;
  }
}

std::uint8_t Mouse::read(int reg, std::int64_t time) {
  time_ = time;
  return static_cast<std::uint8_t>(ports_.read(reg));
}

void Mouse::write(int reg, std::uint8_t value, std::int64_t time) {
  time_ = time;
  ports_.write(reg, value);
}

int Mouse::ppi_port_a_input() {
  polled_ = true;
  move(time_);
  const std::size_t axis = (control_ & kVertical) != 0 ? 1 : 0;
  const int count = (control_ & kLatch) != 0 ? latched_[axis] : std::clamp(counters_[axis], -128, 127);
  const int nibble = (control_ & kHighNibble) != 0 ? count >> 4 & 15 : count & 15;
  return (0xF0 & ~pressed_) | nibble;
}

void Mouse::ppi_port_c_output(int latch, bool, bool upper_out) {
  const int before = control_;
  control_ = upper_out ? latch & 0xF0 : 0xF0;
  const int rising = control_ & ~before;
  if ((rising & kLatch) != 0) {
    move(time_);
    for (std::size_t axis = 0; axis < counters_.size(); ++axis) {
      latched_[axis] = std::clamp(counters_[axis], -128, 127);
      counters_[axis] = 0;
    }
  }
  if ((control_ & kInterruptOff) != 0) {
    next_event_ = INT64_MAX;
  } else if (next_event_ == INT64_MAX) {
    next_event_ = time_ + (kTimerPeriod << rate_);
  }
}

void Mouse::set_rate(std::uint8_t value) {
  // Something else is meant by the other bits (Jantouki Strike writes A4).
  if ((value & 0xFC) == 0) {
    rate_ = value;
  }
}

bool Mouse::run_to(std::int64_t time) {
  if (time < next_event_) {
    return false;
  }
  next_event_ += kTimerPeriod << rate_;
  return true;
}

bool Mouse::take_polled() {
  const bool polled = polled_;
  polled_ = false;
  return polled;
}

void Mouse::sync_state(emu::StateArchive& archive) {
  archive.section("mouse", 1, [&] {
    archive.sync_array("moving", std::span(moving_));
    archive.sync_array("moved", std::span(moved_));
    archive.sync_array("counters", std::span(counters_));
    archive.sync_array("latched", std::span(latched_));
    archive.sync("pressed", pressed_);
    archive.sync("control", control_);
    archive.sync("rate", rate_);
    archive.sync("frame_time", frame_time_);
    archive.sync("next_event", next_event_);
    ports_.sync_state(archive);
  });
}

} // namespace vitrine::cores::pc98
