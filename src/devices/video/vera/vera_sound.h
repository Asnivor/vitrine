// SPDX-License-Identifier: BSD-2-Clause AND GPL-3.0-or-later
// Copyright (c) 2020 Frank van den Hoef
// Derived from: the Commander X16 emulator (github.com/X16Community/x16-emulator) @ 15ebcbbf45, src/vera_psg.c and
//               src/vera_pcm.c, 2-clause BSD
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// VERA's sound: sixteen voices (pulse, sawtooth, triangle or noise) and a 4K queue of samples, both put out every 512
// dots, 48,828 times a second.
class VeraSound {
public:
  static constexpr int kSampleDots = 512;

  void reset();
  void run_to(std::int64_t dot);
  void set_synth(StereoSynth* synth, int synth_hz) {
    synth_ = synth;
    synth_hz_ = synth_hz;
  }
  void set_frame_start(std::int64_t start) { frame_start_ = start; }

  // One of the voices' 64 registers, in VERA's memory from $1F9C0.
  void write_voice(int reg, std::uint8_t value);

  void write_control(std::uint8_t value);
  [[nodiscard]] std::uint8_t read_control() const;
  void write_rate(std::uint8_t value) { rate_ = value; }
  [[nodiscard]] std::uint8_t rate() const { return rate_; }
  void write_sample(std::uint8_t value);
  // Less than a quarter full: the AFLOW interrupt.
  [[nodiscard]] bool almost_empty() const { return count_ < 1024; }
  // When it next takes from the queue at the soonest.
  [[nodiscard]] std::int64_t next_sample() const { return next_sample_; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Voice {
    std::uint16_t frequency = 0;
    std::uint16_t volume = 0;
    bool left = false;
    bool right = false;
    std::uint8_t width = 0;
    std::uint8_t waveform = 0;
    std::uint8_t noise = 0;
    std::uint32_t phase = 0;
  };
  struct Output {
    int left = 0;
    int right = 0;
  };

  [[nodiscard]] Output mix_voices();
  void step_samples();
  [[nodiscard]] std::uint8_t take();
  [[nodiscard]] std::int16_t take_word();

  StereoSynth* synth_ = nullptr;
  std::int64_t synth_hz_ = 1;
  std::int64_t frame_start_ = 0;
  std::int64_t next_sample_ = 0;
  Output output_; // what the synth last had

  std::array<Voice, 16> voices_{};
  std::uint16_t noise_state_ = 1;

  std::array<std::uint8_t, 4095> queue_{}; // 4K on the chip, of which one byte can't be used
  int write_at_ = 0;
  int read_at_ = 0;
  int count_ = 0;
  std::uint8_t control_ = 0;
  std::uint8_t rate_ = 0;
  std::uint8_t phase_ = 0;
  std::int16_t left_ = 0;
  std::int16_t right_ = 0;
};

} // namespace vitrine::devices
