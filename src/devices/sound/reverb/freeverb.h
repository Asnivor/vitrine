// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// A stereo reverb after Jezar's Freeverb (public domain): eight parallel comb filters with damping in
// their feedback, then four series all-passes, per channel, the right's delays a little longer than the
// left's. Applied to finished interleaved stereo s16 audio, in place. Plain float arithmetic in a fixed
// order, so the same input gives the same output (an export repeats exactly).
//
// For listening only: nothing about it is ever part of a machine's state.
class Freeverb {
public:
  explicit Freeverb(int sample_rate);

  // 0-100 each. Room: the tail's length; damping: how fast the highs die; wet: the reverb's level
  // (the dry signal stays at full); width: the reverb's stereo spread.
  void set(int room, int damping, int wet, int width);
  void process(std::span<std::int16_t> stereo);
  void clear();

private:
  struct Comb {
    std::vector<float> buffer;
    std::size_t at = 0;
    float store = 0;
    float process(float in, float feedback, float damp1, float damp2);
  };
  struct Allpass {
    std::vector<float> buffer;
    std::size_t at = 0;
    float process(float in);
  };

  std::array<Comb, 8> comb_l_, comb_r_;
  std::array<Allpass, 4> all_l_, all_r_;
  float feedback_ = 0.84f, damp1_ = 0.2f, damp2_ = 0.8f, wet1_ = 0, wet2_ = 0, wet_ = 0;
};

} // namespace vitrine::devices
