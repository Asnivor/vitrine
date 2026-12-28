// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Kevin Thacker, Sandro Ronco
// Derived from: MAME @ db241df3f0 src/mame/ddr/kc_m.cpp (the IRM layouts, palette and video modes)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::cores::kc85 {

// The KC 85's IRM picture: 320 x 256 pixels in 40 bytes of 8 pixels per row, set into the monitor's
// 4:3 border. On the KC 85/2 and 3 the 16 KB IRM holds the pixel bytes at 0000-27FF and colour bytes
// (one per 8 x 4 block) at 2800-31FF. On the KC 85/4 and 5 the 64 KB IRM holds two screens of 16 KB
// pixels + 16 KB colour at 0000/4000 and 8000/C000. The colour byte gives one of 16 foreground and
// 8 background colours, with a blink and a half-tone bit; the 4-colour high-resolution mode (the
// 85/4's FPIX) makes the pixel and colour bytes two bit planes (black, red, cyan, white).
class Video {
public:
  static constexpr int kActiveWidth = 320;
  static constexpr int kActiveHeight = 256;
  static constexpr int kBorderX = 16;
  static constexpr int kBorderY = 16;
  static constexpr int kWidth = kActiveWidth + 2 * kBorderX;
  static constexpr int kHeight = kActiveHeight + 2 * kBorderY;

  Video();
  void reset();

  // Renders the frame from the IRM. `advanced`: KC 85/4 and 5 layout; `screen1`: BILD selects the
  // second screen; `high_resolution`: the 4-colour mode; `blink_state`/`blink_enable`: the hardware
  // blink's current state and PIO B bit 7.
  void render(std::span<const std::uint8_t> irm, bool advanced, bool screen1, bool high_resolution, bool blink_state,
              bool blink_enable);

  [[nodiscard]] emu::VideoView view() const {
    return {pixels_.data(), kWidth, kHeight, kWidth, kWidth, kWidth * 3 / 4, 1};
  }
  [[nodiscard]] std::span<const std::uint32_t> pixels() const { return pixels_; }

private:
  void draw_block(int x, int y, std::uint8_t colour_byte, std::uint8_t gfx_byte, bool high_resolution, bool blink_state,
                  bool blink_enable);
  std::array<std::uint32_t, static_cast<std::size_t>(kWidth) * kHeight> pixels_{};
};

} // namespace vitrine::cores::kc85
