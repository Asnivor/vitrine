// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::rx78 {

// The RX-78's picture: 192 by 184 dots in six planes of 5K. Each plane has a colour of its own, of two bits for each of
// red, green and blue, and belongs to the layer in front or to the one behind; where dots of one layer meet, their
// colours are combined. What no plane covers is the background, and so is the border.
//
// Times are in cycles of the CPU, which are the dots too, from the start of the frame.
class Video {
public:
  static constexpr std::size_t kPlanes = 6;
  static constexpr std::size_t kPlaneSize = 0x1400;

  static constexpr int kLineCycles = 260;
  static constexpr int kLines = 262;
  static constexpr int kFrameCycles = kLineCycles * kLines;
  static constexpr int kWidth = 208;
  static constexpr int kHeight = 240;
  static constexpr int kPictureEnd = 212; // the first line below the 184 of the picture

  Video() : pixels_(static_cast<std::size_t>(kWidth) * kHeight) { update_colours(); }

  void power_on();
  void begin_frame() { drawn_ = 0; }
  // Draws up to this moment: before the memory or a register changes, and at the end of the frame.
  void draw_to(int cycle);

  // The CPU's view: one plane read, several written at once.
  [[nodiscard]] std::uint8_t read(std::size_t offset) const {
    return read_plane_ >= 1 && read_plane_ <= kPlanes ? memory_[(read_plane_ - 1) * kPlaneSize + offset] : 0xFF;
  }
  void write(std::size_t offset, std::uint8_t value) {
    for (std::size_t plane = 0; plane < kPlanes; ++plane) {
      if ((written_planes_ >> plane & 1) != 0) {
        memory_[plane * kPlaneSize + offset] = value;
      }
    }
  }
  void set_read_plane(std::uint8_t value) { read_plane_ = value; }
  void set_written_planes(std::uint8_t value) { written_planes_ = value; }

  void set_plane_colour(std::size_t plane, std::uint8_t value);
  void set_layers(std::uint8_t value);
  void set_background(std::uint8_t value);
  void set_shown_planes(std::uint8_t value);

  [[nodiscard]] const std::uint32_t* pixels() const { return pixels_.data(); }
  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kCellDots = 8;
  static constexpr int kCells = kWidth / kCellDots; // of a line shown, one of border at each side
  static constexpr int kTopBorder = 28;
  static constexpr std::size_t kFirstByte = 0x2C0;
  static constexpr std::size_t kLineBytes = 24;

  void draw_cell(int line, int cell);
  void update_colours();

  std::array<std::uint8_t, kPlanes * kPlaneSize> memory_{};
  std::array<std::uint8_t, kPlanes> plane_colours_{};
  std::uint8_t layers_ = 0; // the planes in front
  std::uint8_t background_ = 0;
  std::uint8_t shown_planes_ = 0;
  std::uint8_t read_plane_ = 0;
  std::uint8_t written_planes_ = 0;

  std::array<std::uint32_t, 64> colours_{}; // of each combination of lit planes
  std::vector<std::uint32_t> pixels_;
  int drawn_ = 0; // cells of this frame, over all its lines
};

} // namespace vitrine::cores::rx78
