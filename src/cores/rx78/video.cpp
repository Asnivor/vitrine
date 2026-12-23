// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/rx78/video.h"

#include <algorithm>

namespace vitrine::cores::rx78 {
namespace {

// A colour register's byte: bits 0, 1 and 2 are red, green and blue at half strength, and 4, 5 and 6 raise them to
// full. The upper bit alone gives nothing (MAME's rx78.cpp, and Takeda Toshiya's eRX-78 before it).
std::uint32_t rgb(std::uint8_t value) {
  std::uint32_t colour = 0xFF000000u;
  for (int channel = 0; channel < 3; ++channel) {
    const bool low = (value >> channel & 1) != 0;
    const bool high = (value >> (channel + 4) & 1) != 0;
    const std::uint32_t level = !low ? 0x00u : high ? 0xFFu : 0x7Fu;
    colour |= level << (16 - 8 * channel);
  }
  return colour;
}

constexpr std::uint8_t kColourBits = 0x77;

} // namespace

void Video::power_on() {
  memory_.fill(0);
  plane_colours_.fill(0);
  layers_ = 0;
  background_ = 0;
  shown_planes_ = 0;
  read_plane_ = 0;
  written_planes_ = 0;
  update_colours();
}

void Video::set_plane_colour(std::size_t plane, std::uint8_t value) {
  plane_colours_[plane] = value & kColourBits;
  update_colours();
}
void Video::set_layers(std::uint8_t value) {
  layers_ = value & 0x3F;
  update_colours();
}
void Video::set_background(std::uint8_t value) {
  background_ = value & kColourBits;
  update_colours();
}
void Video::set_shown_planes(std::uint8_t value) {
  shown_planes_ = value & 0x3F;
  update_colours();
}

void Video::update_colours() {
  for (std::size_t dots = 0; dots < colours_.size(); ++dots) {
    const auto lit = dots & shown_planes_;
    std::uint8_t front = 0;
    std::uint8_t behind = 0;
    bool black = false;
    for (std::size_t plane = 0; plane < kPlanes; ++plane) {
      if ((lit >> plane & 1) == 0) {
        continue;
      }
      ((layers_ >> plane & 1) != 0 ? front : behind) |= plane_colours_[plane];
      black = black || plane_colours_[plane] == 0;
    }
    // With two layers, a lit plane whose colour is black hides the layer behind (MAME's rx78.cpp).
    if (layers_ != 0 && black) {
      behind = 0;
    }
    colours_[dots] = rgb(front != 0 ? front : behind != 0 ? behind : background_);
  }
}

void Video::draw_to(int cycle) {
  const int line = std::min(cycle / kLineCycles, kHeight);
  const int cell = line == kHeight ? 0 : std::min((cycle % kLineCycles) / kCellDots, kCells);
  const int target = line * kCells + cell;
  while (drawn_ < target) {
    draw_cell(drawn_ / kCells, drawn_ % kCells);
    ++drawn_;
  }
}

void Video::draw_cell(int line, int cell) {
  std::uint32_t* out = pixels_.data() + static_cast<std::size_t>(line) * kWidth +
                       static_cast<std::size_t>(cell) * kCellDots;
  if (line < kTopBorder || line >= kPictureEnd || cell == 0 || cell == kCells - 1) {
    std::fill_n(out, kCellDots, colours_[0]);
    return;
  }
  const std::size_t offset =
      kFirstByte + static_cast<std::size_t>(line - kTopBorder) * kLineBytes + static_cast<std::size_t>(cell - 1);
  std::array<unsigned, kPlanes> bytes;
  for (std::size_t plane = 0; plane < kPlanes; ++plane) {
    bytes[plane] = memory_[plane * kPlaneSize + offset];
  }
  for (int dot = 0; dot < kCellDots; ++dot) {
    unsigned lit = 0;
    for (std::size_t plane = 0; plane < kPlanes; ++plane) {
      lit |= (bytes[plane] >> dot & 1) << plane;
    }
    out[dot] = colours_[lit];
  }
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("rx78_video", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync_array("plane_colours", std::span(plane_colours_));
    archive.sync("layers", layers_);
    archive.sync("background", background_);
    archive.sync("shown_planes", shown_planes_);
    archive.sync("read_plane", read_plane_);
    archive.sync("written_planes", written_planes_);
  });
  if (archive.is_reading()) {
    update_colours();
  }
}

} // namespace vitrine::cores::rx78
