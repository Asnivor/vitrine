// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/video/beam.h"

#include <algorithm>
#include <cmath>

namespace vitrine::host {

namespace {

// Half a frame behind the newest one: room for a frame that comes late, or two refreshes that come close together.
constexpr double kBehind = 0.5;
constexpr double kLost = 0.75;     // further out than this, it starts again
constexpr double kPull = 0.05;     // of the error, a refresh
constexpr double kMostPull = 0.01; // of a refresh: a difference in brightness nobody sees

} // namespace

double beam_light(const double (&levels)[3], double gain, double row, double from, double to) {
  double light = 0;
  for (int age = 0; age < 3; ++age) {
    const double start = row * kBeamPictureTime - age;
    const double end = start + std::clamp(levels[age] * gain, 0.0, 1.0);
    light += std::max(std::min(end, to) - std::max(start, from), 0.0);
  }
  return light / (to - from);
}

BeamClock::Window BeamClock::refresh(double step, double since) {
  const double wanted = std::clamp(since, 0.0, 1.0) - kBehind;
  const double error = wanted - at_;
  if (!running_ || std::abs(error) > kLost) {
    running_ = true;
    at_ = wanted;
  } else {
    step *= 1.0 + std::clamp(error * kPull, -kMostPull, kMostPull);
  }
  const Window window{at_, at_ + step};
  at_ = window.to;
  return window;
}

} // namespace vitrine::host
