// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) Olivier Galibert
// Derived from: MAME @ db241df3f0 src/mame/apple/lisavideo.cpp (the walk through the PROM), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::lisa {

// The raster as the video PROM draws it: a frame is a walk through the PROM, one state for every sixteen pixels, which
// is four clocks of the processor. The Macintosh XL's differs from the Lisa's in nothing but this PROM.
class Raster {
public:
  static constexpr std::size_t kPromBytes = 256;
  static constexpr int kStateClocks = 4;
  static constexpr int kStatePixels = 16;

  struct State {
    std::uint16_t address;  // in words from the start of the picture
    bool visible;
    bool sync;              // the composite sync
    bool serial;            // the serial number's bit
  };
  struct Line {
    std::uint32_t end;      // the state after its last
    std::uint16_t address;  // of its first word
    int row;                // of the picture, or -1
  };

  // Throws std::runtime_error if the PROM never ends a frame.
  explicit Raster(std::span<const std::uint8_t> prom);

  [[nodiscard]] const State& state(std::uint32_t index) const { return states_[index]; }
  [[nodiscard]] std::uint32_t states() const { return static_cast<std::uint32_t>(states_.size()); }
  [[nodiscard]] int clocks() const { return static_cast<int>(states_.size()) * kStateClocks; }
  [[nodiscard]] const std::vector<Line>& lines() const { return lines_; }
  [[nodiscard]] int width() const { return width_; }
  [[nodiscard]] int height() const { return height_; }
  // The state in which the vertical retrace interrupts.
  [[nodiscard]] std::uint32_t retrace() const { return retrace_; }

private:
  std::vector<State> states_;
  std::vector<Line> lines_;
  int width_ = 0;
  int height_ = 0;
  std::uint32_t retrace_ = 0;
};

} // namespace vitrine::cores::lisa
