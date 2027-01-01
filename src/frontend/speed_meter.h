// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>

namespace vitrine::frontend {

// How many frames a second the machine runs at, for the counter on the picture. It goes from the start of one frame to
// the start of another: to count the frames of half a second by the clock would be wrong by up to one of thirty, and
// show a steady 60 as anything from 58 to 62. Every loop that runs frames tells it: plain play, unthrottled, rewinding.
class SpeedMeter {
public:
  // Before a frame, or several in a row, run
  void begins(std::uint64_t now_ns) {
    if (!started_) {
      started_ = true;
      frames_ = 0;
      from_ns_ = now_ns;
    } else if (now_ns - from_ns_ >= kWindowNs && frames_ != 0) {
      rate_ = static_cast<double>(frames_) * 1e9 / static_cast<double>(now_ns - from_ns_);
      frames_ = 0;
      from_ns_ = now_ns;
    }
    last_ns_ = now_ns;
  }
  // So many have run since
  void ran(int frames) { frames_ += static_cast<std::uint64_t>(frames); }
  // 0 when nothing has run for a while
  double rate(std::uint64_t now_ns) {
    if (started_ && now_ns > last_ns_ && now_ns - last_ns_ >= kStillNs) {
      started_ = false;
      rate_ = 0;
    }
    return rate_;
  }

private:
  static constexpr std::uint64_t kWindowNs = 500'000'000, kStillNs = 1'000'000'000;
  bool started_ = false;
  std::uint64_t frames_ = 0, from_ns_ = 0, last_ns_ = 0;
  double rate_ = 0;
};

} // namespace vitrine::frontend
