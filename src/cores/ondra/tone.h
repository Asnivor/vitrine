// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::ondra {

// The Ondra's speaker: a multivibrator whose pitch three outputs choose through diodes, seven tones and silence. Its
// waveform is no square wave, so a recorded period of each tone (44100 samples a second) is repeated.
[[nodiscard]] std::span<const std::int16_t> tone_period(int tone);

class ToneGenerator {
public:
  static constexpr int kSampleRate = 44'100;

  explicit ToneGenerator(int clock_hz) : clock_hz_(clock_hz) {}

  void set_volume(int percent) { volume_ = percent; }
  void reset() {
    tone_ = 0;
    position_ = 0;
  }
  // Another tone (0 to 7, 0 for silence) from `time` on, in the clocks of the frame.
  void select(int tone, devices::StereoSynth& out, std::uint32_t time);
  void run_until(devices::StereoSynth& out, std::uint32_t time);
  void end_frame(devices::StereoSynth& out, std::uint32_t frame_clocks);

  void sync_state(emu::StateArchive& archive);

private:
  void set_level(devices::StereoSynth& out, std::uint32_t time, int level);

  int clock_hz_;
  int volume_ = 0;
  int tone_ = 0;
  std::uint32_t position_ = 0; // in the tone's period, in samples
  std::int64_t next_ = 0;      // when the next sample is due, in clocks times the sample rate
  int level_ = 0;
};

} // namespace vitrine::cores::ondra
