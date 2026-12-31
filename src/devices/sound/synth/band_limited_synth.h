// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk (not upstream) src/BizHawk.Emulation.Cores/Sound/BandLimitedSynth.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// Band-limited step synthesis (blip_buf's idea with a longer, flat kernel): a level change arriving
// between output samples is spread over a windowed sinc, so integrating the result gives a
// band-limited step with no aliasing. 48 taps, flat to about 17 kHz at 44.1 kHz, -78 dB stopband.
//
// Input time is in the source's own clock (e.g. CPU T-states); output is at the sample rate given
// to set_rates(). Fully deterministic, including across platforms: the kernel is a precomputed table
// and the state (pending deltas, phase, integrator) is saved in savestates.
class BandLimitedSynth {
public:
  // `max_samples_per_frame`: the most output samples one frame can produce.
  explicit BandLimitedSynth(int max_samples_per_frame = 2048);

  void set_rates(double clock_rate, double sample_rate);

  // A level step of `delta` at `time` input clocks into the current frame.
  void add_delta(std::uint32_t time, int delta);
  // Ends a frame of `time` input clocks.
  void end_frame(std::uint32_t time);
  [[nodiscard]] int samples_available() const { return static_cast<int>(offset_); }
  // Integrates and emits `count` samples to out[0], out[stride], out[2*stride]...
  void read_samples(std::int16_t* out, int count, int stride);
  void clear();

  void sync_state(emu::StateArchive& ar, std::string_view tag);

private:
  friend class StereoSynth;

  // The output sample that a step's kernel begins at, and how far into it the step is.
  struct Place {
    int index;
    int phase;
  };
  [[nodiscard]] Place place_of(std::uint32_t time) const;
  void add_delta(Place place, int delta);

  std::vector<float> deltas_;
  double factor_ = 1.0;
  double offset_ = 0.0;
  double integrator_ = 0.0;
};

// A machine's whole sound output: a band-limited synth per channel, clocked in the machine's own
// clock, into which every source (beeper, PSG, tape) adds its level changes, then a one-pole DC
// blocker standing in for the output coupling capacitor. Because every source shares the clock,
// the sample count per frame is exactly what the machine's clock and frame length give.
class StereoSynth {
public:
  // `max_samples_per_frame`: the most output samples one frame can produce (a machine whose frames
  // vary, as the CPC's do, needs room for its longest).
  explicit StereoSynth(int max_samples_per_frame = 2048) : left_(max_samples_per_frame), right_(max_samples_per_frame) {}

  void set_rates(double clock_rate, double sample_rate);

  void add_delta(std::uint32_t time, int left, int right);
  // Ends the frame and returns its interleaved stereo samples (valid until the next call).
  std::span<const std::int16_t> end_frame(std::uint32_t time);
  void clear();

  void sync_state(emu::StateArchive& ar);

private:
  BandLimitedSynth left_, right_;
  std::vector<std::int16_t> out_;
  double dc_in_l_ = 0, dc_out_l_ = 0, dc_in_r_ = 0, dc_out_r_ = 0;
  double dc_pole_ = 0.99935;
};

} // namespace vitrine::devices
