// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/cdp1861/cdp1861.h"
#include "emu/core.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::cores {

// The part of a CDP1861's or CDP1864's raster that a television shows, as a core's picture.
//
// The chip's frame is a few machine cycles shorter than its nominal length when the CPU is out of step with it, so it
// doesn't stay with the core's frame, which keeps the nominal length and with it the sound's. The core shows the last
// raster completed; a running program's raster gains a frame on it about once a minute, and one picture is passed over.
class PixieScreen {
public:
  struct Window {
    int first_line;
    int lines;
    int virtual_width; // in square pixels, for `lines` of them
  };
  static constexpr int kFirstDot = 12;
  static constexpr int kDots = 96; // 64 of picture and 16 of border each side
  static constexpr Window kNtsc = {18, 242, 335};
  static constexpr Window kPal = {20, 288, 405};

  // `scale` widens each dot, for a machine that draws something finer over the picture.
  PixieScreen(const devices::Cdp1861Timing& timing, const Window& window, int scale = 1)
      : chip_(timing), window_(window), scale_(scale),
        frame_(static_cast<std::size_t>(width()) * static_cast<std::size_t>(window.lines), 0xFF000000u) {
    for (std::size_t colour = 0; colour < palette_.size(); ++colour) {
      palette_[colour] = devices::Cdp1861::rgb(static_cast<std::uint8_t>(colour));
    }
  }

  // For a machine whose colours aren't the chip's: what the raster's sixteen numbers stand for.
  void set_palette(const std::array<std::uint32_t, 16>& palette) { palette_ = palette; }

  [[nodiscard]] devices::Cdp1861& chip() { return chip_; }
  [[nodiscard]] int width() const { return kDots * scale_; }
  [[nodiscard]] int height() const { return window_.lines; }
  [[nodiscard]] std::uint32_t* pixels() { return frame_.data(); }

  // The start of a machine cycle. True when a new picture is ready.
  bool machine_cycle(devices::Cdp1802State state) {
    if (!chip_.machine_cycle(state)) {
      return false;
    }
    std::uint32_t* out = frame_.data();
    for (int line = 0; line < window_.lines; ++line) {
      const std::uint8_t* in = chip_.pixels() +
                               static_cast<std::ptrdiff_t>(line + window_.first_line) * devices::Cdp1861::kLineDots +
                               kFirstDot;
      for (int dot = 0; dot < kDots; ++dot) {
        const std::uint32_t colour = palette_[in[dot] & 0x0F];
        for (int copy = 0; copy < scale_; ++copy) {
          *out++ = colour;
        }
      }
    }
    return true;
  }

  [[nodiscard]] emu::VideoView view() const {
    return {frame_.data(), width(), height(), width(), window_.virtual_width, window_.lines, 1};
  }

private:
  devices::Cdp1861 chip_;
  Window window_;
  int scale_;
  std::array<std::uint32_t, 16> palette_{};
  std::vector<std::uint32_t> frame_;
};

} // namespace vitrine::cores
