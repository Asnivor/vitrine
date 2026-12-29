// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Jean-Francois DEL NERO
// Derived from: MAME @ db241df3f0 src/devices/video/ef9365.cpp (the registers and the character ROM's layout)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/video/ef9367/ef9367.h"

#include <algorithm>

namespace vitrine::devices {

void Ef9367::reset() {
  control1_ = control2_ = delta_x_ = delta_y_ = pending_ = 0;
  size_ = 0x11;
  x_ = y_ = 0;
  busy_ = false;
  ready_at_ = time_;
}

std::uint8_t Ef9367::peek(int reg) const {
  switch (reg & 15) {
  case 0:
  case 15:
    return static_cast<std::uint8_t>(kLightPen | (blanking_ ? kBlanking : 0) | (busy_ ? 0 : kReady) |
                                     (outside(x_, y_) ? kOutside : 0) | pending_ | (pending_ != 0 ? 0x80 : 0));
  case 1:
    return control1_;
  case 2:
    return control2_;
  case 3:
    return size_;
  case 5:
    return delta_x_;
  case 7:
    return delta_y_;
  case 8:
    return static_cast<std::uint8_t>(x_ >> 8);
  case 9:
    return static_cast<std::uint8_t>(x_);
  case 10:
    return static_cast<std::uint8_t>(y_ >> 8);
  case 11:
    return static_cast<std::uint8_t>(y_);
  case 12:
  case 13:
    return 0; // the light pen's
  default:
    return 0xFF;
  }
}

std::uint8_t Ef9367::read(int reg) {
  const auto value = peek(reg);
  if ((reg & 15) == 0) {
    pending_ = 0; // but not by the status register's other address
  }
  return value;
}

bool Ef9367::font_dot(int character, int x, int y) const {
  const int bit = y * 5 + x;
  const auto at = static_cast<std::size_t>(character * 5 + bit / 8);
  return at < font_.size() && (font_[at] << (bit & 7) & 0x80) != 0;
}

// Busy for so many clocks that the display leaves free: it has 64 of a line's 96 in 256 of a frame's lines, unless the
// high-speed mode does without it.
void Ef9367::engage(std::int64_t clocks) {
  constexpr std::int64_t kShown = 64;
  busy_ = true;
  std::int64_t at = time_;
  if (!showing()) {
    ready_at_ = at + clocks;
    return;
  }
  while (clocks > 0) {
    const std::int64_t in_frame = at % clocks_per_frame_;
    const std::int64_t in_line = in_frame % kClocksPerLine;
    const bool shown = in_frame / kClocksPerLine >= blank_lines_;
    if (shown && in_line < kShown) {
      at += kShown - in_line;
      continue;
    }
    const std::int64_t step = std::min(clocks, kClocksPerLine - in_line);
    at += step;
    clocks -= step;
  }
  ready_at_ = at;
}

// Busy with the whole memory, which it goes through as the display does, from the next frame's start.
void Ef9367::engage_frames(int frames) {
  busy_ = true;
  ready_at_ = (time_ / clocks_per_frame_ + 1 + frames) * clocks_per_frame_;
}

void Ef9367::run_to(std::int64_t time) {
  time_ = std::max(time_, time);
  if (busy_ && time_ >= ready_at_) {
    busy_ = false;
    pending_ |= control1_ & 0x40;
  }
  const bool blanking = time_ % clocks_per_frame_ < std::int64_t{blank_lines_} * kClocksPerLine;
  if (blanking && !blanking_) {
    pending_ |= control1_ & 0x20;
  }
  blanking_ = blanking;
}

std::int64_t Ef9367::next_event() const {
  const std::int64_t frame = time_ / clocks_per_frame_ * clocks_per_frame_;
  const std::int64_t edge = frame + (blanking_ ? std::int64_t{blank_lines_} * kClocksPerLine : clocks_per_frame_);
  return busy_ ? std::min(edge, ready_at_) : edge;
}

void Ef9367::sync_state(emu::StateArchive& archive) {
  archive.section("ef9367", 1, [&] {
    archive.sync("control1", control1_);
    archive.sync("control2", control2_);
    archive.sync("size", size_);
    archive.sync("delta_x", delta_x_);
    archive.sync("delta_y", delta_y_);
    archive.sync("x", x_);
    archive.sync("y", y_);
    archive.sync("pending", pending_);
    archive.sync("tall", tall_);
    archive.sync("blanking", blanking_);
    archive.sync("busy", busy_);
    archive.sync("time", time_);
    archive.sync("ready_at", ready_at_);
  });
}

} // namespace vitrine::devices
