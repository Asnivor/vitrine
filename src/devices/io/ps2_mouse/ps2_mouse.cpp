// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The commands and the packets are those of IBM's PS/2 Mouse Technical Reference.

#include "devices/io/ps2_mouse/ps2_mouse.h"

#include <algorithm>
#include <cstdlib>
#include <span>

namespace vitrine::devices {
namespace {

enum Command {
  kScaleOne = 0xE6,
  kScaleTwo = 0xE7,
  kSetResolution = 0xE8,
  kStatusRequest = 0xE9,
  kStreamMode = 0xEA,
  kReadData = 0xEB,
  kResetWrap = 0xEC,
  kSetWrap = 0xEE,
  kRemoteMode = 0xF0,
  kReadType = 0xF2,
  kSetRate = 0xF3,
  kEnable = 0xF4,
  kDisable = 0xF5,
  kDefaults = 0xF6,
  kResend = 0xFE,
  kReset = 0xFF
};
constexpr std::uint8_t kAcknowledge = 0xFA;
constexpr std::uint8_t kNotUnderstood = 0xFE;
constexpr std::uint8_t kTestPassed = 0xAA;
constexpr std::uint8_t kType = 0x00;
constexpr int kTestMicroseconds = 300'000;
constexpr int kMost = 255;

} // namespace

void Ps2Mouse::power_on() {
  count_ = 0;
  command_ = 0;
  wrap_ = false;
  set_defaults();
  test_time_ = kTestMicroseconds;
}

void Ps2Mouse::set_defaults() {
  remote_ = false;
  enabled_ = false;
  double_scale_ = false;
  resolution_ = 2;
  rate_ = 100;
  x_ = 0;
  y_ = 0;
  reported_ = buttons_;
  sample_time_ = 0;
}

void Ps2Mouse::move(int x, int y, std::uint8_t buttons) {
  buttons_ = buttons;
  if (enabled_ || remote_) {
    x_ += x;
    y_ += y;
  }
}

void Ps2Mouse::put(std::uint8_t value) {
  if (count_ < queue_.size()) {
    queue_[count_++] = value;
  }
}

std::uint8_t Ps2Mouse::take_byte() {
  last_ = queue_[0];
  std::shift_left(queue_.begin(), queue_.end(), 1);
  --count_;
  return last_;
}

// With the scale at two to one, small movements count for less and large ones for double.
int Ps2Mouse::scaled(int distance) const {
  constexpr std::array<int, 6> kSmall{0, 1, 1, 3, 6, 9};
  if (!double_scale_ || remote_) {
    return distance;
  }
  const int size = std::abs(distance);
  const int result = size < 6 ? kSmall[static_cast<std::size_t>(size)] : size * 2;
  return distance < 0 ? -result : result;
}

void Ps2Mouse::put_packet() {
  const int moved_x = std::clamp(x_, -kMost, kMost);
  const int moved_y = std::clamp(y_, -kMost, kMost);
  x_ -= moved_x;
  y_ -= moved_y;
  const int x = std::clamp(scaled(moved_x), -kMost, kMost);
  const int y = std::clamp(-scaled(moved_y), -kMost, kMost); // up is positive
  reported_ = buttons_;
  put(static_cast<std::uint8_t>(0x08 | buttons_ | (x < 0 ? 0x10 : 0) | (y < 0 ? 0x20 : 0)));
  put(static_cast<std::uint8_t>(x));
  put(static_cast<std::uint8_t>(y));
  sample_time_ = 1'000'000 / rate_;
}

void Ps2Mouse::advance(int microseconds) {
  if (test_time_ > 0) {
    test_time_ -= microseconds;
    if (test_time_ <= 0) {
      put(kTestPassed);
      put(kType);
    }
    return;
  }
  sample_time_ = std::max(sample_time_ - microseconds, 0);
  const bool news = x_ != 0 || y_ != 0 || buttons_ != reported_;
  if (enabled_ && !remote_ && !wrap_ && command_ == 0 && news && sample_time_ == 0 && count_ == 0) {
    put_packet();
  }
}

void Ps2Mouse::receive(std::uint8_t value) {
  if (value == kResend) {
    count_ = 0;
    put(last_);
    return;
  }
  count_ = 0; // what was on its way is given up
  test_time_ = 0;
  if (wrap_ && value != kReset && value != kResetWrap) {
    put(value);
  } else if (command_ != 0 && value < kScaleOne) {
    take_parameter(value);
  } else {
    execute(value);
  }
}

void Ps2Mouse::take_parameter(std::uint8_t value) {
  constexpr std::array<std::uint8_t, 7> kRates{10, 20, 40, 60, 80, 100, 200};
  const bool valid = command_ == kSetRate ? std::ranges::find(kRates, value) != kRates.end() : value < 4;
  if (!valid) {
    put(kNotUnderstood);
    return;
  }
  if (command_ == kSetRate) {
    rate_ = value;
  } else {
    resolution_ = value;
  }
  command_ = 0;
  put(kAcknowledge);
}

void Ps2Mouse::execute(std::uint8_t command) {
  command_ = 0;
  if (command < kScaleOne || command == 0xED || command == 0xEF || command == 0xF1 ||
      (command > kDefaults && command < kResend)) {
    put(kNotUnderstood);
    return;
  }
  put(kAcknowledge);
  switch (command) {
  case kScaleOne:
    double_scale_ = false;
    break;
  case kScaleTwo:
    double_scale_ = true;
    break;
  case kSetResolution:
  case kSetRate:
    command_ = command;
    break;
  case kStatusRequest: {
    const int held =
        ((buttons_ & kLeft) != 0 ? 4 : 0) | ((buttons_ & kMiddle) != 0 ? 2 : 0) | ((buttons_ & kRight) != 0 ? 1 : 0);
    put(static_cast<std::uint8_t>((remote_ ? 0x40 : 0) | (enabled_ ? 0x20 : 0) | (double_scale_ ? 0x10 : 0) | held));
    put(resolution_);
    put(rate_);
    break;
  }
  case kStreamMode:
    remote_ = false;
    break;
  case kReadData:
    put_packet();
    break;
  case kResetWrap:
    wrap_ = false;
    break;
  case kSetWrap:
    wrap_ = true;
    break;
  case kRemoteMode:
    remote_ = true;
    break;
  case kReadType:
    put(kType);
    break;
  case kEnable:
    enabled_ = true;
    x_ = 0;
    y_ = 0;
    reported_ = buttons_;
    break;
  case kDisable:
    enabled_ = false;
    break;
  case kDefaults:
    set_defaults();
    break;
  case kReset:
    wrap_ = false;
    set_defaults();
    test_time_ = kTestMicroseconds;
    break;
  default:
    break;
  }
}

void Ps2Mouse::sync_state(emu::StateArchive& archive) {
  archive.section("Ps2Mouse", 1, [&] {
    archive.sync_array("queue", std::span(queue_));
    archive.sync("count", count_);
    archive.sync("last", last_);
    archive.sync("command", command_);
    archive.sync("wrap", wrap_);
    archive.sync("remote", remote_);
    archive.sync("enabled", enabled_);
    archive.sync("double_scale", double_scale_);
    archive.sync("resolution", resolution_);
    archive.sync("rate", rate_);
    archive.sync("x", x_);
    archive.sync("y", y_);
    archive.sync("buttons", buttons_);
    archive.sync("reported", reported_);
    archive.sync("test_time", test_time_);
    archive.sync("sample_time", sample_time_);
  });
}

} // namespace vitrine::devices
