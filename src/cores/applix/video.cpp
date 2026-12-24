// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// How the words become dots, and the sixteen colours, follow MAME's driver (src/mame/applix/applix.cpp, BSD-3-Clause,
// Robbbert). The timing is from the "1616 Hardware Construction Manual".

#include "cores/applix/video.h"

#include <algorithm>
#include <cstddef>

namespace vitrine::cores::applix {
namespace {

constexpr int kDots = 8; // a character's
// The window, from the starts of the syncs. With the ROM's settings a line's picture starts 24 characters after its
// sync and a field's 60 lines after its own; the window leaves a border of eight characters and 28 lines.
constexpr int kFirstColumn = 16;
constexpr int kColumns = 96;
constexpr int kFirstLine = 32;
constexpr int kLines = 256;
constexpr int kWidth = kColumns * kDots;
// 768 dots at 15 MHz are 51.2 us of a line, 256 lines are 8/9 of what a monitor shows of a field.
constexpr int kVirtualWidth = 768;
constexpr int kVirtualHeight = 520;

constexpr std::array<std::uint32_t, 16> kColours = {
    0xFF000000, // black
    0xFF404040, // dark grey
    0xFF000080, // dark blue
    0xFF0000FF, // mid blue
    0xFF008000, // dark green
    0xFF00FF00, // green
    0xFF00FFFF, // blue grey
    0xFF007F7F, // light blue
    0xFF7F0000, // dark red
    0xFFFF0000, // red
    0xFF7F007F, // dark violet
    0xFFFF00FF, // violet
    0xFF7F7F00, // brown
    0xFFFFFF00, // yellow
    0xFFBFBFBF, // light grey
    0xFFFFFFFF, // white
};

} // namespace

Video::Video()
    : listener_{this}, crtc_(devices::Crtc6845<Listener>::Type::Type2, listener_),
      drawing_(static_cast<std::size_t>(kWidth) * kLines), shown_(drawing_.size()),
      pixels_(drawing_.size(), kColours[0]) {}

void Video::power_on() {
  crtc_.hard_reset();
  std::ranges::fill(drawing_, std::uint8_t{0});
  std::ranges::fill(shown_, std::uint8_t{0});
  show();
  palette_.fill(0);
  latch_ = 0;
  wide_ = false;
  column_ = 0;
  line_ = 0;
}

void Video::start_line() {
  column_ = 0;
  ++line_;
}

void Video::start_field() {
  std::swap(drawing_, shown_);
  std::ranges::fill(drawing_, std::uint8_t{0});
  line_ = 0;
  show();
}

void Video::show() {
  std::ranges::transform(shown_, pixels_.begin(), [](std::uint8_t colour) { return kColours[colour & 0x0F]; });
}

void Video::clock(std::span<const std::uint8_t> ram) {
  crtc_.clock();
  const int x = column_ - kFirstColumn;
  const int y = line_ - kFirstLine;
  ++column_;
  if (x < 0 || x >= kColumns || y < 0 || y >= kLines) {
    return;
  }
  std::uint8_t* out = &drawing_[(static_cast<std::size_t>(y) * kColumns + static_cast<std::size_t>(x)) * kDots];
  if (!crtc_.disptmg()) {
    std::fill_n(out, kDots, static_cast<std::uint8_t>(latch_ >> 4));
    return;
  }
  // A page of 32K: a line of a row of characters is 8K after the one above it.
  const std::size_t word = (static_cast<std::size_t>(latch_ & 0x0F) << 14) |
                           (static_cast<std::size_t>(crtc_.ra() & 7) << 12) |
                           static_cast<std::size_t>(crtc_.vma() & 0xFFF);
  const std::size_t at = word * 2 % ram.size();
  const unsigned bits = (static_cast<unsigned>(ram[at]) << 8) | ram[at + 1];
  if (wide_) {
    for (int dot = 0; dot < kDots; ++dot) {
      out[dot] = palette_[(bits >> (14 - 2 * dot)) & 3];
    }
  } else {
    for (int dot = 0; dot < kDots; ++dot) {
      out[dot] = static_cast<std::uint8_t>((bits >> (12 - 4 * (dot / 2))) & 0x0F);
    }
  }
}

emu::VideoView Video::view() const {
  emu::VideoView view;
  view.pixels = pixels_.data();
  view.width = kWidth;
  view.height = kLines;
  view.pitch = kWidth;
  view.virtual_width = kVirtualWidth;
  view.virtual_height = kVirtualHeight;
  return view;
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] {
    crtc_.sync_state(archive);
    archive.sync_array("drawing", std::span(drawing_));
    archive.sync_array("shown", std::span(shown_));
    archive.sync("column", column_);
    archive.sync("line", line_);
    archive.sync("wide", wide_);
    archive.sync("latch", latch_);
    archive.sync_array("palette", std::span(palette_));
  });
  if (archive.is_reading()) {
    show();
  }
}

} // namespace vitrine::cores::applix
