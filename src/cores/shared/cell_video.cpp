// SPDX-License-Identifier: GPL-2.0-or-later AND BSD-3-Clause
// copyright-holders:Dirk Best (the Apricot), Curt Coder (the Victor 9000)
// Derived from: MAME @ db241df3f0
//               src/mame/act/apricot.cpp and src/mame/act/victor9k.cpp (the displays' cells and attributes)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/shared/cell_video.h"

#include "devices/video/crtc6845/crtc6845.inl"

#include <algorithm>
#include <cstddef>
#include <string_view>

namespace vitrine::cores {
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

CellVideo::CellVideo(Wiring wiring, std::span<const std::uint8_t> memory)
    : wiring_(wiring), memory_(memory), crtc_(devices::Crtc6845<CellVideo>::Type::Type0, *this),
      shown_(wiring == Wiring::kVictor),
      screen_(static_cast<std::size_t>(kWidth) * kHeight), shown_screen_(screen_.size()),
      pixels_(static_cast<std::size_t>(kWidth) * kHeight, colours_[0]) {
  crtc_.hard_reset();
}

void CellVideo::power_on() {
  std::ranges::fill(cells_, std::uint8_t{0});
  std::ranges::fill(screen_, std::uint8_t{0});
  publish();
  crtc_.hard_reset();
}

void CellVideo::set_reset(bool active) {
  if (active && !reset_) {
    crtc_.reset();
  }
  reset_ = active;
}

void CellVideo::set_colours(std::uint32_t normal, std::uint32_t bright) {
  colours_ = {0xFF000000, normal, bright};
  colour_picture();
}

void CellVideo::run_to(std::int64_t clock) {
  const std::int64_t dot = clock * kDotsPerClock;
  while (cell_start_ + cell_dots_ <= dot) {
    next_cell();
  }
}

void CellVideo::next_cell() {
  if (crtc_.disptmg()) {
    draw_cell();
  }
  cell_start_ += cell_dots_;
  if (!reset_) {
    crtc_.clock();
  }
  cell_dots_ = wide_cells() ? kGraphicsDots : kTextDots;
  // Not at the horizontal sync, which the Apricot's ROM puts on the last character shown.
  if (drawn_ && !crtc_.disptmg()) {
    end_line();
  }
  if (crtc_.vsync() && !vsync_) {
    end_field();
  }
  vsync_ = crtc_.vsync();
}

bool CellVideo::wide_cells() const {
  constexpr int kWideAddress = 0x2000;
  return wiring_ == Wiring::kVictor ? (crtc_.vma() & kWideAddress) != 0 : !text_;
}

CellVideo::Row CellVideo::victor_row(int cell) const {
  constexpr int kUpperFontAddress = 0x1000;
  constexpr int kSecret = 0x1000;
  constexpr int kUnderlineAllowed = 0x2000;
  constexpr int kDim = 0x4000;
  constexpr int kReverse = 0x8000;
  const auto address = static_cast<std::size_t>(((crtc_.vma() & kUpperFontAddress) != 0 ? 0x10000 : 0) |
                                                (cell & 0x7FF) << 5 | (crtc_.ra() & 15) << 1);
  int dots = memory_[address] | memory_[address + 1] << 8;
  // The character's own row says whether the underline is here.
  if ((cell & kUnderlineAllowed) != 0 && (dots & 0x8000) != 0) {
    dots = 0xFFFF;
  } else if ((cell & kSecret) != 0) {
    dots = 0;
  }
  if (((cell & kReverse) != 0) != crtc_.cudisp()) {
    dots = ~dots;
  }
  return {dots, (cell & kDim) != 0 ? 1 : 2};
}

CellVideo::Row CellVideo::apricot_row(int cell) const {
  const auto address = static_cast<std::size_t>((cell & 0x7FF) << 5 | (crtc_.ra() & 15) << 1);
  int dots = memory_[address] | memory_[address + 1] << 8;
  if (!text_) {
    return {dots, 1};
  }
  constexpr int kStrikeAllowed = 0x1000;
  constexpr int kUnderlineAllowed = 0x2000;
  constexpr int kBright = 0x4000;
  constexpr int kReverse = 0x8000;
  // The character's own row says whether a line may be drawn through it here.
  const bool line = crtc_.cudisp() || ((cell & kStrikeAllowed) != 0 && (dots & 0x4000) != 0) ||
                    ((cell & kUnderlineAllowed) != 0 && (dots & 0x8000) != 0);
  dots = line ? 0xFFFF : dots;
  dots = (cell & kReverse) != 0 ? ~dots : dots;
  return {dots, (cell & kBright) != 0 ? 2 : 1};
}

void CellVideo::draw_cell() {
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

  const auto at = static_cast<std::size_t>(crtc_.vma() & static_cast<int>(kCells - 1)) * 2;
  const int cell = cells_[at] | cells_[at + 1] << 8;
  auto [dots, colour] = wiring_ == Wiring::kVictor ? victor_row(cell) : apricot_row(cell);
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

void CellVideo::end_line() {
  ++line_;
  drawn_ = false;
  x_ = 0;
}

void CellVideo::end_field() {
  const int first = std::min(line_ * 2, kHeight);
  std::fill(screen_.begin() + static_cast<std::ptrdiff_t>(first) * kWidth, screen_.end(), std::uint8_t{0});
  publish();
  line_ = 0;
}

void CellVideo::publish() {
  shown_screen_ = screen_;
  colour_picture();
}

void CellVideo::colour_picture() {
  for (std::size_t dot = 0; dot < shown_screen_.size(); ++dot) {
    pixels_[dot] = colours_[shown_screen_[dot]];
  }
}

void CellVideo::sync_state(emu::StateArchive& archive) {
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
    archive.sync("vsync", vsync_);
    sync_dots(archive, "screen", screen_);
    sync_dots(archive, "shown_screen", shown_screen_);
    if (archive.is_reading()) {
      colour_picture();
    }
  });
}

} // namespace vitrine::cores
