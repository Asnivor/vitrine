// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/msx_mouse/msx_mouse.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

constexpr std::int32_t kMostMoved = 4096; // a program that never reads it doesn't save up more

// What the counter gives: a movement right or down counts down. What is over the byte's range waits for the next time.
std::uint8_t take_count(std::int32_t& moved) {
  const auto now = std::clamp<std::int32_t>(moved, -127, 127);
  moved -= now;
  return static_cast<std::uint8_t>(-now);
}

} // namespace

void MsxMouse::reset() {
  strobed_ = 0;
  moved_x_ = moved_y_ = 0;
  count_x_ = count_y_ = 0;
  nibble_ = kLastNibble;
  strobe_ = left_ = right_ = false;
}

void MsxMouse::move(int x, int y, bool left, bool right) {
  moved_x_ = std::clamp(moved_x_ + x, -kMostMoved, kMostMoved);
  moved_y_ = std::clamp(moved_y_ + y, -kMostMoved, kMostMoved);
  left_ = left;
  right_ = right;
}

void MsxMouse::set_strobe(bool high, std::int64_t clock) {
  if (high == strobe_) {
    return;
  }
  strobe_ = high;
  if (clock - strobed_ > lapse_) {
    nibble_ = kLastNibble;
  }
  strobed_ = clock;
  const bool upper_half = nibble_ % 2 != 0; // the next one, which only a rising edge brings
  if (high != upper_half) {
    return;
  }
  nibble_ = static_cast<std::uint8_t>((nibble_ + 1) % (kLastNibble + 1));
  if (nibble_ == 0) {
    count_x_ = take_count(moved_x_);
    count_y_ = take_count(moved_y_);
  }
}

std::uint8_t MsxMouse::pins() const {
  const std::uint8_t count = nibble_ < 2 ? count_x_ : count_y_;
  const auto half = static_cast<std::uint8_t>(nibble_ % 2 == 0 ? count >> 4 : count & 0x0F);
  return static_cast<std::uint8_t>(half | (left_ ? 0 : 0x10) | (right_ ? 0 : 0x20));
}

void MsxMouse::sync_state(emu::StateArchive& archive) {
  archive.section("msx_mouse", 1, [&] {
    archive.sync("strobed", strobed_);
    archive.sync("moved_x", moved_x_);
    archive.sync("moved_y", moved_y_);
    archive.sync("count_x", count_x_);
    archive.sync("count_y", count_y_);
    archive.sync("nibble", nibble_);
    archive.sync("strobe", strobe_);
    archive.sync("left", left_);
    archive.sync("right", right_);
  });
}

} // namespace vitrine::devices
