// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"

#include <cstdint>
#include <memory>
#include <span>

namespace vitrine::devices {

// Yamaha's YM2610 (OPNB): four FM channels, three tones as the AY's, and samples from two ROMs, six channels at a fixed
// rate (A) and one at any (B). Aaron Giles' ymfm behind Vitrine's timing. Time is the chip's own clock, counted from
// power-on and never reset. Bring the chip up to date with run_to() before every access.
class Ym2610 {
public:
  // The synth's clock runs `synth_clocks` cycles in `chip_clocks` of the chip's.
  Ym2610(int synth_clocks, int chip_clocks);
  ~Ym2610();

  // The samples' ROMs, which have to stay where they are.
  void set_samples(std::span<const std::uint8_t> a, std::span<const std::uint8_t> b);

  void reset();
  // `frame_start` is where the synth's frame began, in its own cycles.
  void run_to(std::int64_t clock, StereoSynth& synth, std::int64_t frame_start);

  // The four addresses: the first registers' number and data, then the second ones'.
  void write(int address, std::uint8_t value);
  [[nodiscard]] std::uint8_t read(int address);

  [[nodiscard]] bool interrupt() const;
  // The clock at which a timer next expires, or INT64_MAX.
  [[nodiscard]] std::int64_t next_event() const;

  // The gains, in 256ths, from ymfm's 16-bit samples to the synth: the FM sound with the samples, and the tones.
  void set_gain(int music, int tones);

  void sync_state(emu::StateArchive& archive);

private:
  struct Engine;
  std::unique_ptr<Engine> engine_;
};

} // namespace vitrine::devices
