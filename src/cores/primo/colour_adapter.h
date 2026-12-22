// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::primo {

// The C-64's colour adapter: a box of its own, with a Z80, between the machine's picture and the television. The first
// rows of the 256 lines are not picture but its data: a control row, three palettes, and one row of colours for each
// row of elements (4x4, 6x6 or 6x9 dots). It works here a frame at a time, by its description and its program.
class ColourAdapter {
public:
  static constexpr int kRows = 256;
  static constexpr int kRowBytes = 32;
  static constexpr std::size_t kPictureSize = static_cast<std::size_t>(kRows) * kRowBytes;
  // Behind the picture's 256 lines come this many in the margin's colour, then blanking.
  static constexpr int kBottomMargin = 31;

  using Picture = std::span<const std::uint8_t, kPictureSize>;

  void power_on();
  // The palette for the frame, from the control row's list and times.
  void next_frame(Picture picture);
  // Draws line `row` of the 256: 256 dots. A row in the margin is all margin.
  void draw_row(Picture picture, int row, std::uint32_t* dots) const;
  [[nodiscard]] std::uint32_t margin(Picture picture) const;

  void sync_state(emu::StateArchive& archive);

private:
  int palette_ = 1;       // 1 to 3, the row it is in
  std::uint8_t time_ = 0; // frames it has left
};

} // namespace vitrine::cores::primo
