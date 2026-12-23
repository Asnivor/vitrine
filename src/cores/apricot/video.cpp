// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Dirk Best
// Derived from: MAME src/mame/act/apricot.cpp (the display's cells and attributes)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/apricot/video.h"

#include "devices/video/crtc6845/crtc6845.inl"

#include <algorithm>
#include <cstddef>
#include <string_view>

namespace vitrine::cores::apricot {
namespace {

// A picture in a savestate: four dots a byte.
void sync_dots(emu::StateArchive& archive, std::string_view name, std::vector<std::uint8_t>& dots) {
  std::vector<std::uint8_t> packed(dots.size() / 4);
  for (std::size_t index = 0; index < packed.size(); ++index) {
    const std::uint8_t* four = &dots[index * 4];
    packed[index] = static_cast<std::uint8_t>(four[0] | four[1] << 2 | four[2] << 4 | four[3] << 6);
  }
  archive.sync_array(name, std::span(packed));
  if (archive.is_reading()) {
    for (std::size_t index = 0; index < dots.size(); ++index) {
      dots[index] = static_cast<std::uint8_t>(std::min(packed[index / 4] >> (index % 4 * 2) & 3, 2));
    }
  }
}

} // namespace

Video::Video(std::span<const std::uint8_t> memory)
    : memory_(memory), crtc_(devices::Crtc6845<Video>::Type::Type0, *this),
      screen_(static_cast<std::size_t>(kWidth) * kHeight), shown_screen_(screen_.size()),
      pixels_(static_cast<std::size_t>(kWidth) * kHeight, colours_[0]) {
  crtc_.hard_reset();
}

void Video::power_on() {
  std::ranges::fill(cells_, std::uint8_t{0});
  std::ranges::fill(screen_, std::uint8_t{0});
  publish();
  crtc_.hard_reset();
}

void Video::set_reset(bool active) {
  if (active && !reset_) {
    crtc_.reset();
  }
  reset_ = active;
}

void Video::set_colours(std::uint32_t normal, std::uint32_t bright) {
  colours_ = {0xFF000000, normal, bright};
  colour_picture();
}

void Video::run_to(std::int64_t clock) {
  const std::int64_t dot = clock * kDotsPerClock;
  while (cell_start_ + cell_dots_ <= dot) {
    next_cell();
  }
}

void Video::next_cell() {
  if (crtc_.disptmg()) {
    draw_cell();
  }
  cell_start_ += cell_dots_;
  if (!reset_) {
    crtc_.clock();
  }
  cell_dots_ = text_ ? kTextDots : kGraphicsDots;
  if (crtc_.hsync() && !hsync_) {
    end_line();
  }
  hsync_ = crtc_.hsync();
  if (crtc_.vsync() && !vsync_) {
    end_field();
  }
  vsync_ = crtc_.vsync();
}

void Video::draw_cell() {
  if (!drawn_) {
    drawn_ = true;
    raster_ = crtc_.ra();
  }
  // Both fields' lines stay on the screen, as they do on a real one's slow phosphor. A picture that isn't interlaced
  // has only half the lines, so each is drawn on two.
  const bool interlace = interlaced();
  const int y = line_ * 2 + (interlace ? raster_ & 1 : 0);
  if (y >= kHeight || x_ >= kWidth) {
    return;
  }

  constexpr int kUnderlineAllowed = 0x2000;
  constexpr int kStrikeAllowed = 0x1000;
  constexpr int kBright = 0x4000;
  constexpr int kReverse = 0x8000;
  const auto at = static_cast<std::size_t>(crtc_.vma() & static_cast<int>(kCells - 1)) * 2;
  const int cell = cells_[at] | cells_[at + 1] << 8;
  const auto row = static_cast<std::size_t>((cell & 0x7FF) << 5 | (crtc_.ra() & 15) << 1);
  int dots = memory_[row] | memory_[row + 1] << 8;
  int colour = 1;
  if (text_) {
    // The character's own row says whether a line may be drawn through it here.
    const bool line = crtc_.cudisp() || ((cell & kStrikeAllowed) != 0 && (dots & 0x4000) != 0) ||
                      ((cell & kUnderlineAllowed) != 0 && (dots & 0x8000) != 0);
    dots = line ? 0xFFFF : dots;
    dots = (cell & kReverse) != 0 ? ~dots : dots;
    colour = (cell & kBright) != 0 ? 2 : 1;
  }
  if (!shown_) {
    dots = 0;
  }
  std::uint8_t* target = screen_.data() + static_cast<std::size_t>(y) * kWidth + x_;
  const int count = std::min(cell_dots_, kWidth - x_);
  for (int dot = 0; dot < count; ++dot) {
    target[dot] = static_cast<std::uint8_t>((dots >> dot & 1) != 0 ? colour : 0);
  }
  if (!interlace && y + 1 < kHeight) {
    std::copy_n(target, count, target + kWidth);
  }
  x_ += cell_dots_;
}

void Video::end_line() {
  if (drawn_) {
    ++line_;
  }
  drawn_ = false;
  x_ = 0;
}

void Video::end_field() {
  const int first = std::min(line_ * 2, kHeight);
  std::fill(screen_.begin() + static_cast<std::ptrdiff_t>(first) * kWidth, screen_.end(), std::uint8_t{0});
  publish();
  line_ = 0;
}

void Video::publish() {
  shown_screen_ = screen_;
  colour_picture();
}

void Video::colour_picture() {
  for (std::size_t dot = 0; dot < shown_screen_.size(); ++dot) {
    pixels_[dot] = colours_[shown_screen_[dot]];
  }
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] {
    archive.sync_array("cells", std::span(cells_));
    crtc_.sync_state(archive);
    archive.sync("text", text_);
    archive.sync("shown", shown_);
    archive.sync("reset", reset_);
    archive.sync("cell_start", cell_start_);
    archive.sync("cell_dots", cell_dots_);
    archive.sync("x", x_);
    archive.sync("line", line_);
    archive.sync("raster", raster_);
    archive.sync("drawn", drawn_);
    archive.sync("hsync", hsync_);
    archive.sync("vsync", vsync_);
    sync_dots(archive, "screen", screen_);
    sync_dots(archive, "shown_screen", shown_screen_);
    if (archive.is_reading()) {
      colour_picture();
    }
  });
}

} // namespace vitrine::cores::apricot
