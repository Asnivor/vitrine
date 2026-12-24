// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The raster's measures are those of Emu80 (GPL-3.0-or-later, Viktor Pykhonin), which its author took from the real
// machine's pictures of the test programs named in docs/vector06.md.

#include "cores/vector06/video.h"

#include <algorithm>

namespace vitrine::cores::vector06 {
namespace {

constexpr int kFirstLine = 24; // the first a television shows
constexpr int kFirstPictureLine = 40;
constexpr int kPictureLeft = 181;
constexpr int kLeft = kPictureLeft - Video::kSideBorder;
constexpr int kRight = kLeft + Video::kWidth;
constexpr int kPictureRight = kPictureLeft + Video::kPictureDots;
constexpr int kCellDots = 16;
constexpr int kPlaneSize = 0x2000;
constexpr int kColumnBytes = 256;
// With 512 dots across, an even dot has the two lowest planes and an odd one the other two.
constexpr std::size_t kEvenPlanes = 0x03;
constexpr std::size_t kOddPlanes = 0x0C;

// BBGGGRRR, through a ladder of resistors for each gun.
std::uint32_t colour_of(std::uint8_t value) {
  const auto three = [](std::uint32_t bits) { return (bits << 5) | (bits << 2) | (bits >> 1); };
  const std::uint32_t red = three(value & 7u);
  const std::uint32_t green = three((value >> 3) & 7u);
  const std::uint32_t blue = (value >> 6) * 0x55u;
  return 0xFF000000u | (red << 16) | (green << 8) | blue;
}

} // namespace

Video::Video(std::span<const std::uint8_t, kPlanesSize> planes)
    : planes_(planes), framebuffer_(static_cast<std::size_t>(kWidth) * kHeight, 0xFF000000u) {
  power_on();
}

void Video::power_on() {
  palette_.fill(0);
  colours_.fill(colour_of(0));
  border_ = 0;
  scroll_port_ = 0;
  scroll_ = 0;
  wide_ = false;
}

void Video::set_border(int dot, std::uint8_t colour) {
  if (colour != border_) {
    draw_until(dot);
    border_ = colour;
  }
}

void Video::set_wide(int dot, bool wide) {
  if (wide != wide_) {
    draw_until(dot);
    wide_ = wide;
  }
}

void Video::set_scroll(int dot, std::uint8_t line) {
  draw_until(dot);
  scroll_port_ = line;
}

void Video::write_palette(int dot, std::uint8_t value) {
  draw_until(dot);
  const std::size_t entry = colour_at(dot);
  palette_[entry] = value;
  colours_[entry] = colour_of(value);
}

std::size_t Video::border_colour(int x) const {
  if (!wide_) {
    return border_;
  }
  return border_ & (((x - kPictureLeft) & 1) == 0 ? kEvenPlanes : kOddPlanes);
}

void Video::load_cell(int line, int column) {
  if (line == 0 && column == 0) {
    scroll_ = scroll_port_;
  }
  // the lines are stored from the bottom up
  const int offset = column * kColumnBytes + ((scroll_ - line) & 0xFF);
  for (std::size_t plane = 0; plane < cell_.size(); ++plane) {
    cell_[plane] = planes_[plane * kPlaneSize + static_cast<std::size_t>(offset)];
  }
}

// The colour of a dot (0 to 15) of the cell.
std::size_t Video::cell_colour(int dot) const {
  const int bit = 7 - dot / 2;
  const auto plane = [&](std::size_t index, int weight) { return ((cell_[index] >> bit) & 1) << weight; };
  const auto colour = static_cast<std::size_t>(plane(0, 3) | plane(1, 2) | plane(2, 1) | plane(3, 0));
  return wide_ ? colour & ((dot & 1) == 0 ? kEvenPlanes : kOddPlanes) : colour;
}

std::size_t Video::colour_at(int dot) {
  const int line = dot / kLineDots - kFirstPictureLine;
  const int x = dot % kLineDots;
  if (line < 0 || line >= kPictureLines || x < kPictureLeft || x >= kPictureRight) {
    return border_colour(x);
  }
  const int within = (x - kPictureLeft) % kCellDots;
  if (within == 0) {
    load_cell(line, (x - kPictureLeft) / kCellDots);
  }
  return cell_colour(within);
}

void Video::draw_until(int dot) {
  const int end = std::min(dot, kFrameDots);
  while (dot_ < end) {
    const int line = dot_ / kLineDots;
    const int x = dot_ % kLineDots;
    if (line < kFirstLine) {
      dot_ = kFirstLine * kLineDots;
    } else if (x < kLeft) {
      dot_ += kLeft - x;
    } else if (x >= kRight) {
      dot_ += kLineDots - x;
    } else if (line >= kFirstPictureLine && line < kFirstPictureLine + kPictureLines && x >= kPictureLeft &&
               x < kPictureRight) {
      draw_cell(end);
    } else {
      draw_border(end);
    }
  }
}

void Video::draw_border(int end) {
  const int line = dot_ / kLineDots;
  const int x = dot_ % kLineDots;
  const bool beside = line >= kFirstPictureLine && line < kFirstPictureLine + kPictureLines && x < kPictureLeft;
  const int count = std::min((beside ? kPictureLeft : kRight) - x, end - dot_);
  std::uint32_t* out = framebuffer_.data() + static_cast<std::ptrdiff_t>(line - kFirstLine) * kWidth + (x - kLeft);
  for (int index = 0; index < count; ++index) {
    out[index] = colours_[border_colour(x + index)];
  }
  dot_ += count;
}

// Draws what is left of the cell under the beam, up to `end`.
void Video::draw_cell(int end) {
  const int line = dot_ / kLineDots;
  const int x = dot_ % kLineDots;
  const int within = (x - kPictureLeft) % kCellDots;
  if (within == 0) {
    load_cell(line - kFirstPictureLine, (x - kPictureLeft) / kCellDots);
  }
  const int count = std::min(kCellDots - within, end - dot_);
  std::uint32_t* out = framebuffer_.data() + static_cast<std::ptrdiff_t>(line - kFirstLine) * kWidth + (x - kLeft);
  for (int index = 0; index < count; ++index) {
    out[index] = colours_[cell_colour(within + index)];
  }
  dot_ += count;
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] {
    archive.sync_array("palette", std::span(palette_));
    archive.sync("border", border_);
    archive.sync("scroll_port", scroll_port_);
    archive.sync("scroll", scroll_);
    archive.sync("wide", wide_);
  });
  for (std::size_t entry = 0; entry < palette_.size(); ++entry) {
    colours_[entry] = colour_of(palette_[entry]);
  }
}

} // namespace vitrine::cores::vector06
