// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::vfdgames {

// How bright each segment of a fluorescent display looks. A grid and a plate that are both on light the segment between
// them; the programs go through the grids one after another, over and over, and the eye sees the share of the time.
class VfdMeter {
public:
  static constexpr std::size_t kPlates = 33;
  static constexpr std::size_t kAlways = 32; // what lights up with its grid, whatever the plates

  // A segment that is on for one part in `share` of the time looks fully bright.
  VfdMeter(std::size_t grids, int share)
      : share_(share), lit_(grids * kPlates), last_(grids * kPlates), levels_(grids * kPlates) {}

  void show(std::int64_t now, std::uint32_t grids, std::uint64_t plates) {
    if (grids != grids_ || plates != plates_) {
      collect(now);
      grids_ = grids;
      plates_ = plates;
    }
  }

  void end_frame(std::int64_t now, int cycles) {
    collect(now);
    const auto full = static_cast<std::uint32_t>(std::max(1, cycles / share_));
    for (std::size_t at = 0; at < lit_.size(); ++at) {
      const auto target = static_cast<int>(std::min(lit_[at], full) * std::uint64_t{255} / full);
      // Some programs take longer than a frame to go through their grids, so the frame before counts as well.
      const int seen = std::max(target, int{last_[at]});
      last_[at] = static_cast<std::uint8_t>(target);
      int level = levels_[at];
      // up at once, down over a few frames
      level = seen >= level ? seen : level - std::max(1, (level - seen) * 5 / 8);
      constexpr int kDark = 4;
      levels_[at] = static_cast<std::uint8_t>(level < kDark && seen == 0 ? 0 : level);
      lit_[at] = 0;
    }
  }

  void clear() {
    std::ranges::fill(lit_, 0u);
    std::ranges::fill(last_, std::uint8_t{0});
    std::ranges::fill(levels_, std::uint8_t{0});
    grids_ = 0;
    plates_ = 0;
  }

  // 0 to 255 each, kPlates to a grid, in proportion to the time.
  [[nodiscard]] std::span<const std::uint8_t> levels() const { return levels_; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("fluorescent display", 1, [&] {
      archive.sync_array("lit", std::span(lit_));
      archive.sync_array("last", std::span(last_));
      archive.sync_array("levels", std::span(levels_));
      archive.sync("grids", grids_);
      archive.sync("plates", plates_);
      archive.sync("since", since_);
    });
  }

private:
  void collect(std::int64_t now) {
    const auto cycles = static_cast<std::uint32_t>(now - since_);
    since_ = now;
    if (cycles == 0) {
      return;
    }
    const std::uint64_t on = plates_ | std::uint64_t{1} << kAlways;
    for (std::uint32_t grids = grids_; grids != 0; grids &= grids - 1) {
      const std::size_t row = static_cast<std::size_t>(std::countr_zero(grids)) * kPlates;
      if (row >= lit_.size()) {
        return;
      }
      for (std::uint64_t plates = on; plates != 0; plates &= plates - 1) {
        lit_[row + static_cast<std::size_t>(std::countr_zero(plates))] += cycles;
      }
    }
  }

  int share_;
  std::vector<std::uint32_t> lit_; // cycles, in this frame
  std::vector<std::uint8_t> last_; // the brightness that the frame before asked for
  std::vector<std::uint8_t> levels_;
  std::uint32_t grids_ = 0;
  std::uint64_t plates_ = 0;
  std::int64_t since_ = 0;
};

} // namespace vitrine::cores::vfdgames
