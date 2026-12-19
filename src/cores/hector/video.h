// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::hector {

// The Hector's bitmap picture: four 2-bit colours per byte (low resolution, 32 bytes a line, 78
// lines, and high resolution, 64 bytes a line, 228 lines) selected from the 16-pen palette by the
// colour register (MAME hec2hrp_v.cpp, hector_hr), or the MX 80c's monochrome 8 pixels a byte
// (hector_80c). The active picture sits inside the black border of the machine's video monitor.
// Active sizes are MAME's visible areas: 113 x 78 low resolution (0..112, 0..77), 244 x 228 high
// resolution (0..243, 0..227) and 487 x 228 for the MX 80c.
class Video {
public:
  static constexpr int kBorder = 16;
  static constexpr int kLowWidth = 113;
  static constexpr int kLowHeight = 78;
  static constexpr int kHighWidth = 244;
  static constexpr int kHighHeight = 228;
  static constexpr int k80Width = 487;
  static constexpr int k80Height = 228;
  static constexpr int kPitch = k80Width + 2 * kBorder;
  static constexpr int kMaxHeight = k80Height + 2 * kBorder;

  Video();

  // The four colour indices, as MAME's init_palette starts them (0 black, 1 red, 7 white, 3 yellow).
  void reset_colours();
  void set_colour(int index, std::uint8_t value) { colours_[static_cast<std::size_t>(index & 3)] = value; }
  [[nodiscard]] std::uint8_t colour(int index) const { return colours_[static_cast<std::size_t>(index & 3)]; }

  // Draws the visible picture: `low_vram` is the shared 0x4000-0x49FF bitmap and `high_vram` the
  // 16 KB high-resolution bitmap at 0xC000.
  void render(std::span<const std::uint8_t> low_vram, std::span<const std::uint8_t> high_vram, bool high_resolution,
              bool mode_80c);

  [[nodiscard]] emu::VideoView view() const;

private:
  void clear(int width, int height);
  void draw_hr(std::span<const std::uint8_t> vram, int height_lines, int bytes_per_line, int visible_width,
               int visible_height);
  void draw_80c(std::span<const std::uint8_t> vram);

  std::array<std::uint8_t, 4> colours_{0, 1, 7, 3};
  std::vector<std::uint32_t> pixels_;
  int width_ = kLowWidth + 2 * kBorder;
  int height_ = kLowHeight + 2 * kBorder;
};

} // namespace vitrine::cores::hector
