// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::cores {

// A Cdp1869's visible raster as a core's picture. The machine's frame is the chip's, so it calls draw() once a frame.
class VisScreen {
public:
  template <class Chip>
  void draw(const Chip& chip) {
    const auto pixels = chip.pixels();
    frame_.resize(pixels.size());
    std::transform(pixels.begin(), pixels.end(), frame_.begin(),
                   [](std::uint8_t colour) { return 0xFF000000u | Chip::kRgb[colour]; });
    width_ = Chip::kVisibleDots;
    lines_ = chip.visible_lines();
    virtual_width_ = chip.virtual_width();
  }

  [[nodiscard]] emu::VideoView view() const {
    return {frame_.data(), width_, lines_, width_, virtual_width_, lines_, 1};
  }

private:
  std::vector<std::uint32_t> frame_;
  int width_ = 0;
  int lines_ = 0;
  int virtual_width_ = 0;
};

} // namespace vitrine::cores
