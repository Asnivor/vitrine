// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores {

// A dot of a slow liquid crystal panel, `sixteenths` of the way from one colour to another; it always gets there in the
// end.
[[nodiscard]] inline std::uint32_t slow_dot(std::uint32_t from, std::uint32_t to, int sixteenths) {
  constexpr int kWhole = 16;
  constexpr std::uint32_t kOpaque = 0xFF000000;
  if (from == to) {
    return to;
  }
  std::uint32_t color = kOpaque;
  for (const unsigned shift : {0U, 8U, 16U}) {
    const int before = static_cast<int>(from >> shift & 0xFF);
    const int way = static_cast<int>(to >> shift & 0xFF) - before;
    const int step = way * sixteenths / kWhole;
    color |= static_cast<std::uint32_t>(before + (step != 0 ? step : way)) << shift;
  }
  return color;
}

// What a slow panel shows of the pictures that it is given, one a frame.
class SlowPanel {
public:
  SlowPanel(std::size_t dots, std::uint32_t color) : dots_(dots, color) {}

  void set_slow(bool slow) { slow_ = slow; }

  void follow(std::span<const std::uint32_t> picture) {
    constexpr int kSpeed = 8; // sixteenths of the way in a picture
    for (std::size_t at = 0; at < dots_.size(); ++at) {
      dots_[at] = slow_ ? slow_dot(dots_[at], picture[at], kSpeed) : picture[at];
    }
  }
  // At once: a panel that was off, or a state from before the panel was kept.
  void show(std::span<const std::uint32_t> picture) { std::ranges::copy(picture, dots_.begin()); }

  [[nodiscard]] const std::uint32_t* data() const { return dots_.data(); }

  void sync_state(emu::StateArchive& archive) { archive.sync_array("panel", std::span(dots_)); }

private:
  std::vector<std::uint32_t> dots_;
  bool slow_ = true;
};

} // namespace vitrine::cores
