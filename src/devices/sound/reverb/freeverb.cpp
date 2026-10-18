// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// After Jezar at Dreampoint's Freeverb (public domain, 2000): the structure and its tuning constants.

#include "devices/sound/reverb/freeverb.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

// Freeverb's delays at 44.1 kHz; the right channel's are the left's plus the stereo spread.
constexpr std::array<int, 8> kCombTuning = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
constexpr std::array<int, 4> kAllpassTuning = {556, 441, 341, 225};
constexpr int kStereoSpread = 23;
constexpr float kFixedGain = 0.015f;
constexpr float kScaleRoom = 0.28f, kOffsetRoom = 0.7f, kScaleDamp = 0.4f, kScaleWet = 3.0f;
constexpr float kAllpassFeedback = 0.5f;

std::size_t scaled(int samples, int rate) { return static_cast<std::size_t>(samples * rate / 44100); }

} // namespace

float Freeverb::Comb::process(float in, float feedback, float damp1, float damp2) {
  const float out = buffer[at];
  store = out * damp2 + store * damp1;
  buffer[at] = in + store * feedback;
  at = at + 1 == buffer.size() ? 0 : at + 1;
  return out;
}

float Freeverb::Allpass::process(float in) {
  const float buffered = buffer[at];
  buffer[at] = in + buffered * kAllpassFeedback;
  at = at + 1 == buffer.size() ? 0 : at + 1;
  return buffered - in;
}

Freeverb::Freeverb(int sample_rate) {
  for (std::size_t i = 0; i < 8; ++i) {
    comb_l_[i].buffer.assign(scaled(kCombTuning[i], sample_rate), 0.0f);
    comb_r_[i].buffer.assign(scaled(kCombTuning[i] + kStereoSpread, sample_rate), 0.0f);
  }
  for (std::size_t i = 0; i < 4; ++i) {
    all_l_[i].buffer.assign(scaled(kAllpassTuning[i], sample_rate), 0.0f);
    all_r_[i].buffer.assign(scaled(kAllpassTuning[i] + kStereoSpread, sample_rate), 0.0f);
  }
  set(50, 50, 30, 100);
}

void Freeverb::set(int room, int damping, int wet, int width) {
  const auto unit = [](int v) { return static_cast<float>(std::clamp(v, 0, 100)) / 100.0f; };
  feedback_ = unit(room) * kScaleRoom + kOffsetRoom;
  damp1_ = unit(damping) * kScaleDamp;
  damp2_ = 1.0f - damp1_;
  wet_ = unit(wet) * kScaleWet;
  const float w = unit(width);
  wet1_ = wet_ * (w / 2.0f + 0.5f);
  wet2_ = wet_ * ((1.0f - w) / 2.0f);
}

void Freeverb::clear() {
  for (auto* bank : {&comb_l_, &comb_r_}) {
    for (auto& c : *bank) {
      std::fill(c.buffer.begin(), c.buffer.end(), 0.0f);
      c.store = 0;
      c.at = 0;
    }
  }
  for (auto* bank : {&all_l_, &all_r_}) {
    for (auto& a : *bank) {
      std::fill(a.buffer.begin(), a.buffer.end(), 0.0f);
      a.at = 0;
    }
  }
}

void Freeverb::process(std::span<std::int16_t> stereo) {
  for (std::size_t i = 0; i + 1 < stereo.size(); i += 2) {
    const float l = static_cast<float>(stereo[i]), r = static_cast<float>(stereo[i + 1]);
    const float input = (l + r) * kFixedGain;
    float out_l = 0, out_r = 0;
    for (std::size_t c = 0; c < 8; ++c) {
      out_l += comb_l_[c].process(input, feedback_, damp1_, damp2_);
      out_r += comb_r_[c].process(input, feedback_, damp1_, damp2_);
    }
    for (std::size_t a = 0; a < 4; ++a) {
      out_l = all_l_[a].process(out_l);
      out_r = all_r_[a].process(out_r);
    }
    const float mixed_l = l + out_l * wet1_ + out_r * wet2_;
    const float mixed_r = r + out_r * wet1_ + out_l * wet2_;
    stereo[i] = static_cast<std::int16_t>(std::clamp(mixed_l, -32768.0f, 32767.0f));
    stereo[i + 1] = static_cast<std::int16_t>(std::clamp(mixed_r, -32768.0f, 32767.0f));
  }
}

} // namespace vitrine::devices
