// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/olivetti/m20.cpp (BSD-3-Clause, copyright-holders Christian Grossler)

#include "cores/m20/video.h"

#include <algorithm>

namespace vitrine::cores::m20 {
namespace {

// The window, from the starts of the syncs. With the ROM's settings a line of 40 characters begins its 32 of picture 6
// after its sync, and a field of 275 lines its 256 lines 19 after its own.
constexpr int kFirstColumn = 5;
constexpr int kColumns = 34;
constexpr int kFirstLine = 13;
constexpr int kLines = 268;
constexpr int kWidth = kColumns * Video::kDots;

// The ROM's 40 characters by 275 lines.
constexpr int kUsualField = 40 * 275;
// A monitor holds its picture between these: a sync that comes sooner is ignored, and without one the field ends.
constexpr int kShortestField = 8'000;
constexpr int kLongestField = 16'000;

constexpr std::uint32_t kBlack = 0xFF000000;

} // namespace

Video::Video()
    : listener_{this}, crtc_(devices::Crtc6845<Listener>::Type::Type2, listener_),
      drawing_(static_cast<std::size_t>(kColumns) * kLines), shown_(drawing_.size()),
      pixels_(static_cast<std::size_t>(kWidth) * kLines, kBlack) {
  power_on();
}

void Video::power_on() {
  crtc_.hard_reset();
  std::ranges::fill(drawing_, std::uint16_t{0});
  std::ranges::fill(shown_, std::uint16_t{0});
  show();
  column_ = 0;
  line_ = 0;
  characters_ = 0;
  field_characters_ = kUsualField;
  vertical_sync_ = false;
  field_ended_ = false;
}

void Video::start_line() {
  column_ = 0;
  ++line_;
}

void Video::end_field() {
  std::swap(drawing_, shown_);
  std::ranges::fill(drawing_, std::uint16_t{0});
  show();
  line_ = 0;
  field_characters_ = characters_;
  characters_ = 0;
  field_ended_ = true;
}

bool Video::take_field_end() {
  const bool ended = field_ended_;
  field_ended_ = false;
  return ended;
}

void Video::clock(std::span<const std::uint8_t, kMemorySize> memory) {
  crtc_.clock();
  ++characters_;
  if ((vertical_sync_ && characters_ >= kShortestField) || characters_ >= kLongestField) {
    end_field();
  }
  vertical_sync_ = false;
  const int x = column_ - kFirstColumn;
  const int y = line_ - kFirstLine;
  ++column_;
  if (!crtc_.disptmg() || x < 0 || x >= kColumns || y < 0 || y >= kLines) {
    return;
  }
  // The 32 characters of a line lie side by side; the sixteen lines of a row follow one another.
  const auto address = static_cast<std::size_t>(crtc_.vma());
  const std::size_t word = (address & 0x1F) | static_cast<std::size_t>(crtc_.ra() & 0x0F) << 5 | (address & 0x1E0) << 4;
  drawing_[static_cast<std::size_t>(y) * kColumns + static_cast<std::size_t>(x)] =
      static_cast<std::uint16_t>(memory[2 * word] << 8 | memory[2 * word + 1]);
}

void Video::show() {
  std::uint32_t* out = pixels_.data();
  for (const std::uint16_t dots : shown_) {
    for (int bit = kDots - 1; bit >= 0; --bit) {
      *out = (dots >> bit & 1) != 0 ? phosphor_ : kBlack;
      ++out;
    }
  }
}

void Video::set_phosphor(std::uint32_t colour) {
  phosphor_ = colour;
  show();
}

emu::VideoView Video::view() const {
  emu::VideoView view;
  view.pixels = pixels_.data();
  view.width = kWidth;
  view.height = kLines;
  view.pitch = kWidth;
  // The picture's 512 by 256 dots fill a 4:3 screen.
  view.virtual_width = kWidth;
  view.virtual_height = kLines * (kColumns - 2) * kDots * 3 / (4 * kHeight);
  return view;
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] {
    crtc_.sync_state(archive);
    archive.sync_array("drawing", std::span(drawing_));
    archive.sync_array("shown", std::span(shown_));
    archive.sync("column", column_);
    archive.sync("line", line_);
    archive.sync("characters", characters_);
    archive.sync("field_characters", field_characters_);
    archive.sync("vertical_sync", vertical_sync_);
    archive.sync("field_ended", field_ended_);
  });
  if (archive.is_reading()) {
    show();
  }
}

} // namespace vitrine::cores::m20
