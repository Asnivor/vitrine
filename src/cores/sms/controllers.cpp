// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/bus/sms_ctrl/ (see controllers.h), copyright-holders Fabio Priuli, Enik
// Land

#include "cores/sms/controllers.h"

#include <algorithm>
#include <span>

namespace vitrine::cores::sms {
namespace {

constexpr std::int32_t kPaddleMost = 255;
constexpr std::int32_t kMiddle = 128;
constexpr std::int32_t kPaddleTurn = 5; // in a frame, by the pad's left and right
constexpr std::uint8_t kBallRoll = 6;   // the same for the ball
constexpr std::int64_t kBallJapanClocks = 179; // 20,000 steps a second, as MAME has it: not measured

} // namespace

Port::Port(emu::ControllerDefinition& controller, int player, bool pads_only) : axes_(!pads_only) {
  const std::string start = "P" + std::to_string(player) + " ";
  const std::string group = "Controller " + std::to_string(player);
  constexpr std::array<const char*, 6> kNames = {"Up", "Down", "Left", "Right", "B1", "B2"};
  for (std::size_t index = 0; index < kNames.size(); ++index) {
    buttons_[index] = controller.add_button(start + kNames[index], group);
  }
  if (axes_) {
    gun_x_ = controller.add_axis(start + "Gun X", {0, kAimMost, kAimMost / 2}, group);
    gun_y_ = controller.add_axis(start + "Gun Y", {0, kAimMost, kAimMost / 2}, group);
    paddle_ = controller.add_axis(start + "Paddle X", {0, kPaddleMost, kMiddle}, group);
  }
  reset();
}

void Port::reset() {
  held_ = 0;
  paddle_axis_ = paddle_place_ = kMiddle;
  ball_.fill(0);
  counted_.fill(0);
  read_.fill(0);
  ball_lines_ = 0x0F;
  ball_axis_ = 0;
  th_ = true;
  th_rose_ = 0;
}

void Port::sample(const emu::InputFrame& input) {
  held_ = 0;
  for (std::size_t index = 0; index < buttons_.size(); ++index) {
    if (input.pressed(buttons_[index])) {
      held_ = static_cast<std::uint8_t>(held_ | 1U << index);
    }
  }
  if (!axes_) {
    return;
  }
  aim_x_ = input.axis(gun_x_);
  aim_y_ = input.axis(gun_y_);

  const std::int32_t axis = input.axis(paddle_);
  if (axis != paddle_axis_) { // it has the last word only when it moves
    paddle_axis_ = paddle_place_ = axis;
  }
  paddle_place_ += pressed(kRight) ? kPaddleTurn : 0;
  paddle_place_ -= pressed(kLeft) ? kPaddleTurn : 0;
  paddle_place_ = std::clamp(paddle_place_, std::int32_t{0}, kPaddleMost);

  // Rolled to the left or up, a count goes up.
  ball_[0] = static_cast<std::uint8_t>(ball_[0] + (pressed(kLeft) ? kBallRoll : 0) - (pressed(kRight) ? kBallRoll : 0));
  ball_[1] = static_cast<std::uint8_t>(ball_[1] + (pressed(kUp) ? kBallRoll : 0) - (pressed(kDown) ? kBallRoll : 0));
}

std::uint8_t Port::lines(std::int64_t clock) const {
  constexpr std::uint8_t kAll = 0x3F;
  constexpr int kPaddleClocks = 100; // the paddle shows its halves in turns by itself, about as fast
  switch (device_) {
  case PortDevice::Pad:
    return static_cast<std::uint8_t>(~held_ & kAll);
  case PortDevice::Gun:
    return static_cast<std::uint8_t>(~(held_ & kFirst) & kAll);
  case PortDevice::Ball:
    return static_cast<std::uint8_t>((~held_ & (kFirst | kSecond)) | ball_lines_);
  case PortDevice::BallJapan: {
    switch (clock / kBallJapanClocks % 5) {
    case 0:
      return static_cast<std::uint8_t>(ball_[0] >> 4);
    case 1:
      return static_cast<std::uint8_t>(0x10 | (ball_[0] & 0x0F));
    case 2:
      return static_cast<std::uint8_t>(ball_[1] >> 4);
    case 3:
      return static_cast<std::uint8_t>(0x10 | (ball_[1] & 0x0F));
    default: // the buttons, on the two lowest lines here
      return static_cast<std::uint8_t>(~((held_ & (kFirst | kSecond)) >> 4) & kAll);
    }
  }
  case PortDevice::Paddle: {
    const bool upper = clock / kPaddleClocks % 2 != 0;
    return static_cast<std::uint8_t>((upper ? kSecond | paddle_place_ >> 4 : paddle_place_ & 0x0F) | (~held_ & kFirst));
  }
  case PortDevice::None:
    break;
  }
  return kAll;
}

// The Sports Pad gives four bits at each change of TH: across, its upper half and its lower, and then the same up and
// down. What it has given is taken off its counts. After a while of peace it starts with the first again.
void Port::set_th(bool high, std::int64_t clock) {
  constexpr std::int64_t kPeace = 512;
  if (device_ == PortDevice::BallJapan) {
    return;
  }
  if (high == th_) {
    return;
  }
  th_ = high;
  if (high) {
    ball_lines_ = static_cast<std::uint8_t>((read_[ball_axis_] - counted_[ball_axis_]) & 0x0F);
    if (ball_axis_ != 0) {
      counted_ = read_;
    }
    ball_axis_ ^= 1;
    th_rose_ = clock;
    return;
  }
  if (clock - th_rose_ > kPeace) {
    ball_axis_ = 0;
  }
  read_[ball_axis_] = ball_[ball_axis_];
  ball_lines_ = static_cast<std::uint8_t>((read_[ball_axis_] - counted_[ball_axis_]) >> 4 & 0x0F);
}

void Port::sync_state(emu::StateArchive& archive) {
  archive.section("port", 1, [&] {
    archive.sync("held", held_);
    archive.sync("aim_x", aim_x_);
    archive.sync("aim_y", aim_y_);
    archive.sync("paddle_axis", paddle_axis_);
    archive.sync("paddle_place", paddle_place_);
    archive.sync_array("ball", std::span(ball_));
    archive.sync_array("counted", std::span(counted_));
    archive.sync_array("read", std::span(read_));
    archive.sync("ball_lines", ball_lines_);
    archive.sync("ball_axis", ball_axis_);
    archive.sync("th", th_);
    archive.sync("th_rose", th_rose_);
  });
  ball_axis_ &= 1;
}

} // namespace vitrine::cores::sms
