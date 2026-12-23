// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/color_monitor.h"

#include <algorithm>
#include <span>

namespace vitrine::cores::ibmpc {
namespace {

// The window of the raster that is shown, counted from the sync pulses. The pulse of the 40-column modes, which blanks
// the beam, is 160 dots long; the display is adjusted to keep it off the screen.
constexpr int kFirstDot = 160;
constexpr int kFirstLine = 18;
constexpr int kVirtualHeight = 576; // a dot is 2.4 times as high as wide

// The display follows a sync pulse that comes about when it expects one, and goes on by itself when none does.
constexpr int kEarliestLineEnd = 840;
constexpr int kLatestLineEnd = 976;
constexpr int kEarliestFieldEnd = 200;
constexpr int kLatestFieldEnd = 310;

// The IBM 5153's colours. Its brown is made in the monitor: dark yellow with the green halved.
constexpr std::array<std::uint32_t, 16> kRgbiColors{
    0xFF000000, 0xFF0000AA, 0xFF00AA00, 0xFF00AAAA, 0xFFAA0000, 0xFFAA00AA, 0xFFAA5500, 0xFFAAAAAA,
    0xFF555555, 0xFF5555FF, 0xFF55FF55, 0xFF55FFFF, 0xFFFF5555, 0xFFFF55FF, 0xFFFFFF55, 0xFFFFFFFF};

} // namespace

ColorMonitor::ColorMonitor(Output output)
    : output_(output), screen_(static_cast<std::size_t>(kLineDots) * kLines),
      pixels_(static_cast<std::size_t>(kWidth) * kHeight, 0xFF000000), decoder_(output == Output::kCompositeNew) {}

std::uint8_t* ColorMonitor::beam() {
  return y_ < kLines ? screen_.data() + static_cast<std::size_t>(y_) * kLineDots + x_ : nullptr;
}

void ColorMonitor::advance(int dots, CompositeDecoder::Mode mode) {
  x_ += dots;
  if (x_ >= kLatestLineEnd) {
    end_line(mode);
  }
}

void ColorMonitor::set_syncs(bool horizontal, bool vertical, CompositeDecoder::Mode mode) {
  if (vertical && !vertical_ && y_ >= kEarliestFieldEnd) {
    end_field();
  }
  vertical_ = vertical;
  if (horizontal && !horizontal_ && x_ >= kEarliestLineEnd) {
    end_line(mode);
  }
  horizontal_ = horizontal;
}

void ColorMonitor::end_line(CompositeDecoder::Mode mode) {
  if (y_ < kLines) {
    line_modes_[static_cast<std::size_t>(y_)] = mode;
  }
  x_ = 0;
  if (++y_ >= kLatestFieldEnd) {
    end_field();
  }
}

void ColorMonitor::end_field() {
  for (int y = 0; y < kHeight; ++y) {
    const auto line = static_cast<std::size_t>(y + kFirstLine);
    const std::uint8_t* dots = screen_.data() + line * kLineDots + kFirstDot;
    std::uint32_t* target = pixels_.data() + static_cast<std::size_t>(y) * kWidth;
    if (output_ != Output::kRgb) {
      decoder_.decode_line(line_modes_[line], {dots, static_cast<std::size_t>(kWidth)}, target);
      continue;
    }
    for (int x = 0; x < kWidth; ++x) {
      target[x] = kRgbiColors[dots[x]];
    }
  }
  std::fill(screen_.begin(), screen_.end(), std::uint8_t{0});
  y_ = 0;
  ++fields_;
}

emu::VideoView ColorMonitor::video() const {
  return {pixels_.data(), kWidth, kHeight, kWidth, kWidth, kVirtualHeight, 1};
}

void ColorMonitor::sync_state(emu::StateArchive& archive) {
  archive.section("monitor", 1, [&] {
    archive.sync("x", x_);
    archive.sync("y", y_);
    archive.sync("horizontal", horizontal_);
    archive.sync("vertical", vertical_);
    archive.sync("fields", fields_);
    for (CompositeDecoder::Mode& mode : line_modes_) {
      archive.sync("color_burst", mode.color_burst);
      archive.sync("text_80", mode.text_80);
    }
    archive.sync_array("screen", std::span(screen_));
  });
}

} // namespace vitrine::cores::ibmpc
