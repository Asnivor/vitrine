// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/ps2_mouse/ps2_mouse.h"

#include <algorithm>
#include <span>

namespace vitrine::devices {
namespace {

constexpr std::uint8_t kAcknowledge = 0xFA;
constexpr std::uint8_t kResend = 0xFE;

} // namespace

void Ps2Mouse::set_defaults() {
  rate_ = 100;
  resolution_ = 2;
  scaling_ = false;
  enabled_ = false;
  remote_ = false;
  wrap_ = false;
  x_ = 0;
  y_ = 0;
  changed_ = false;
}

void Ps2Mouse::power_on() {
  set_defaults();
  count_ = 0;
  command_ = 0;
  self_test_ = kSelfTestMicroseconds;
}

void Ps2Mouse::put(std::uint8_t value) {
  if (count_ < static_cast<int>(buffer_.size())) {
    buffer_[static_cast<std::size_t>(count_)] = value;
    ++count_;
  }
}

std::uint8_t Ps2Mouse::take_byte() {
  if (count_ == 0) {
    return last_sent_;
  }
  last_sent_ = buffer_[0];
  std::copy(buffer_.begin() + 1, buffer_.begin() + count_, buffer_.begin());
  --count_;
  return last_sent_;
}

void Ps2Mouse::move(int x, int y) {
  if (x != 0 || y != 0) {
    x_ = std::clamp(x_ + x, -kMostMovement, kMostMovement);
    y_ = std::clamp(y_ + y, -kMostMovement, kMostMovement);
    changed_ = true;
  }
}

void Ps2Mouse::set_buttons(std::uint8_t buttons) {
  if (buttons != buttons_) {
    buttons_ = buttons;
    changed_ = true;
  }
}

// Overflow, signs, a bit that is always set, and the buttons; then the two movements.
void Ps2Mouse::report() {
  put(static_cast<std::uint8_t>((y_ < 0 ? 0x20 : 0) | (x_ < 0 ? 0x10 : 0) | 0x08 | buttons_));
  put(static_cast<std::uint8_t>(x_));
  put(static_cast<std::uint8_t>(y_));
  x_ = 0;
  y_ = 0;
  changed_ = false;
}

void Ps2Mouse::advance(int microseconds) {
  if (self_test_ > 0) {
    self_test_ -= microseconds;
    if (self_test_ <= 0) {
      self_test_ = 0;
      put(0xAA);
      put(0x00);
    }
    return;
  }
  until_report_ = std::max(until_report_ - microseconds, 0);
  if (enabled_ && !remote_ && changed_ && count_ == 0 && until_report_ == 0) {
    report();
    until_report_ = 1'000'000 / std::max<int>(rate_, 10);
  }
}

void Ps2Mouse::receive(std::uint8_t value) {
  if (value == 0xFF) { // reset
    count_ = 0;
    power_on();
    put(kAcknowledge);
    return;
  }
  if (value == kResend) {
    put(last_sent_);
    return;
  }
  count_ = 0; // a command stops what was on its way
  if (wrap_ && value != 0xEC) {
    put(value);
    return;
  }
  if (command_ != 0) {
    if (command_ == 0xF3) {
      rate_ = value;
    } else {
      resolution_ = value & 3;
    }
    command_ = 0;
    put(kAcknowledge);
    return;
  }
  put(kAcknowledge);
  switch (value) {
  case 0xE6: // scaling 1:1
    scaling_ = false;
    break;
  case 0xE7: // scaling 2:1
    scaling_ = true;
    break;
  case 0xE8: // resolution
  case 0xF3: // rate
    command_ = value;
    break;
  case 0xE9: // status
    put(static_cast<std::uint8_t>((remote_ ? 0x40 : 0) | (enabled_ ? 0x20 : 0) | (scaling_ ? 0x10 : 0) |
                                  ((buttons_ & kLeft) != 0 ? 4 : 0) | ((buttons_ & kRight) != 0 ? 1 : 0)));
    put(resolution_);
    put(rate_);
    break;
  case 0xEA:
    remote_ = false;
    break;
  case 0xEB:
    report();
    break;
  case 0xEC:
    wrap_ = false;
    break;
  case 0xEE:
    wrap_ = true;
    break;
  case 0xF0:
    remote_ = true;
    break;
  case 0xF2: // what it is
    put(0x00);
    break;
  case 0xF4:
    enabled_ = true;
    break;
  case 0xF5:
    enabled_ = false;
    break;
  case 0xF6:
    set_defaults();
    break;
  default:
    count_ = 0;
    put(kResend);
    break;
  }
}

void Ps2Mouse::sync_state(emu::StateArchive& archive) {
  archive.section("Ps2Mouse", 1, [&] {
    archive.sync_array("Buffer", std::span(buffer_));
    archive.sync("Count", count_);
    archive.sync("SelfTest", self_test_);
    archive.sync("Command", command_);
    archive.sync("LastSent", last_sent_);
    archive.sync("Rate", rate_);
    archive.sync("Resolution", resolution_);
    archive.sync("Scaling", scaling_);
    archive.sync("Enabled", enabled_);
    archive.sync("Remote", remote_);
    archive.sync("Wrap", wrap_);
    archive.sync("X", x_);
    archive.sync("Y", y_);
    archive.sync("Buttons", buttons_);
    archive.sync("Changed", changed_);
    archive.sync("UntilReport", until_report_);
    count_ = std::clamp(count_, 0, static_cast<int>(buffer_.size()));
  });
}

} // namespace vitrine::devices
