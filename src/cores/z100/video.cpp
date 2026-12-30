// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Angelo Salese, AJR
// Derived from: MAME @ db241df3f0 src/mame/heathzenith/z100.cpp (the video board)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/z100/video.h"

#include "devices/video/crtc6845/crtc6845.inl"

#include <algorithm>
#include <string_view>

namespace vitrine::cores::z100 {
namespace {

// The control port's bits for the colours, in its lowest three and again from bit 4: red, green, blue.
constexpr std::array<int, 3> kPlaneBit = {2, 0, 1}; // blue, red, green

// A picture in a savestate: two dots a byte.
void sync_dots(emu::StateArchive& archive, std::string_view name, std::vector<std::uint8_t>& dots) {
  std::vector<std::uint8_t> packed(dots.size() / 2);
  for (std::size_t index = 0; index < packed.size(); ++index) {
    packed[index] = static_cast<std::uint8_t>(dots[index * 2] | dots[index * 2 + 1] << 4);
  }
  archive.sync_array(name, std::span(packed));
  if (archive.is_reading()) {
    for (std::size_t index = 0; index < packed.size(); ++index) {
      dots[index * 2] = packed[index] & 7;
      dots[index * 2 + 1] = packed[index] >> 4 & 7;
    }
  }
}

} // namespace

Video::Video(bool large, std::span<const std::uint8_t> mapping)
    : large_(large), mapping_(mapping), crtc_(devices::Crtc6845<Video>::Type::Type2, *this),
      screen_(static_cast<std::size_t>(kWidth) * kHeight), shown_(screen_.size()), pixels_(screen_.size()) {}

void Video::power_on() {
  std::ranges::fill(planes_, std::uint8_t{0});
  std::ranges::fill(screen_, std::uint8_t{0});
  shown_ = screen_;
  colour_picture();
  crtc_.hard_reset();
  reset();
}

void Video::reset() {
  control_ = 0xFF;
  first_line_ = 0;
  crtc_.reset();
}

std::size_t Video::place(std::uint32_t offset) const {
  const std::uint32_t plane = offset >> 16 & 3;
  const std::uint32_t mapped = mapping_[(offset >> 11 & 0x1F) << 3 | (offset >> 4 & 7)];
  const std::uint32_t row = (mapped + first_line_) & (large_ ? 0xFFu : 0x7Fu);
  return plane << 16 | row << 8 | (offset & 15) << 4 | (offset >> 7 & 15);
}

void Video::write(std::uint32_t offset, std::uint8_t value) {
  constexpr int kNoMemory = 0x80;
  if ((control_ & kNoMemory) != 0) {
    return;
  }
  const std::size_t at = place(offset);
  planes_[at] = value;
  for (std::size_t plane = 0; plane < kPlanes; ++plane) {
    if ((control_ >> (4 + kPlaneBit[plane]) & 1) == 0) {
      planes_[plane * kPlaneBytes + at % kPlaneBytes] = value;
    }
  }
}

void Video::fill(std::uint8_t value) { std::ranges::fill(planes_, value); }

void Video::run_to(std::int64_t clock) {
  while ((cells_ + 1) * kCellClocksNumerator <= clock * kCellClocksDenominator) {
    ++cells_;
    next_cell();
  }
}

void Video::next_cell() {
  if (crtc_.disptmg()) {
    draw_cell();
  }
  crtc_.clock();
  if (crtc_.hsync() && !hsync_) {
    line_ += drawn_ ? 1 : 0;
    drawn_ = false;
    x_ = 0;
  }
  hsync_ = crtc_.hsync();
  if (crtc_.vsync() && !vsync_) {
    end_field();
  }
  vsync_ = crtc_.vsync();
}

void Video::draw_cell() {
  constexpr int kNoFlash = 0x08;
  constexpr int kCellDots = 8;
  drawn_ = true;
  if (x_ + kCellDots > kWidth || line_ >= kHeight) {
    return;
  }
  int enabled = 0;
  std::array<int, kPlanes> bytes{};
  const int column = crtc_.vma() & (large_ ? 0xFFF : 0x7FF);
  const auto at = static_cast<std::size_t>(column << 4 | (crtc_.ra() & 15));
  for (std::size_t plane = 0; plane < kPlanes; ++plane) {
    enabled |= (control_ >> kPlaneBit[plane] & 1) == 0 ? 1 << plane : 0;
    bytes[plane] = planes_[plane * kPlaneBytes + at];
  }
  const bool flash = (control_ & kNoFlash) == 0;
  const int inverted = crtc_.cudisp() ? 7 : 0;
  std::uint8_t* target = &screen_[static_cast<std::size_t>(line_ * kWidth + x_)];
  for (int bit = kCellDots - 1; bit >= 0; --bit) {
    const int dot = (bytes[0] >> bit & 1) | (bytes[1] >> bit & 1) << 1 | (bytes[2] >> bit & 1) << 2;
    *target++ = static_cast<std::uint8_t>((flash ? 7 : dot ^ inverted) & enabled);
  }
  x_ += kCellDots;
}

void Video::end_field() {
  const int drawn = std::min(line_, kHeight);
  std::fill(screen_.begin() + static_cast<std::ptrdiff_t>(drawn) * kWidth, screen_.end(), std::uint8_t{0});
  shown_ = screen_;
  colour_picture();
  line_ = 0;
}

void Video::set_colours(const std::array<std::uint32_t, 8>& colours) {
  colours_ = colours;
  colour_picture();
}

void Video::colour_picture() {
  for (std::size_t dot = 0; dot < shown_.size(); ++dot) {
    pixels_[dot] = colours_[shown_[dot]];
  }
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] {
    archive.sync_array("planes", std::span(planes_));
    crtc_.sync_state(archive);
    archive.sync("control", control_);
    archive.sync("first_line", first_line_);
    archive.sync("cells", cells_);
    archive.sync("x", x_);
    archive.sync("line", line_);
    archive.sync("drawn", drawn_);
    archive.sync("hsync", hsync_);
    archive.sync("vsync", vsync_);
    sync_dots(archive, "screen", screen_);
    sync_dots(archive, "shown", shown_);
    if (archive.is_reading()) {
      colour_picture();
    }
  });
}

} // namespace vitrine::cores::z100
