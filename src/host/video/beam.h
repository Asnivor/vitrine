// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

namespace vitrine::host {

// CRT-like motion (docs/crt-motion.md): on a display that refreshes several times a frame, each refresh shows only the
// light that a tube's rows give off in that time, as its beam comes down the screen. Times are in frames of the
// machine, 0 the newest frame's start.

// The part of a frame the beam spends on the rows of the picture; the rest is its way back up.
inline constexpr double kBeamPictureTime = 0.92;

// The light a point gives in a refresh lasting from `from` to `to`, as a share of what the display can show: the
// point's row (0 the top, 1 the bottom) is lit from when the beam passes it, at the display's full brightness for as
// long as gives `level` (linear light, 0 to 1) times `gain` over the frame. `levels`: the point in the newest frame,
// the one before and the one before that. The shader (shaders/beam.frag.hlsl) does the same sum.
[[nodiscard]] double beam_light(const double (&levels)[3], double gain, double row, double from, double to);

// Keeps the refreshes' times in step with the machine's frames: they follow on from each other exactly, so every
// point's light adds up, and drift gently to where the frame they need has always come.
class BeamClock {
public:
  struct Window {
    double from = 0, to = 0;
  };
  // A frame has come from the machine.
  void frame() { at_ -= 1.0; }
  // The next refresh. `step`: how much of a frame a refresh lasts. `since`: how much of a frame has gone by since the
  // newest one came.
  Window refresh(double step, double since);
  void reset() { running_ = false; }

private:
  double at_ = 0;
  bool running_ = false;
};

} // namespace vitrine::host
