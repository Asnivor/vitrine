// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"

#include <cstdint>
#include <memory>

namespace vitrine::devices {

// Yamaha's YM2413 (OPLL), the FM chip of MSX-MUSIC: Aaron Giles' ymfm behind Vitrine's timing. Time is the chip's clock
// from the start of the frame, which is also the synth's. Bring the chip up to date with run_to() before a data write.
class Ym2413 {
public:
  Ym2413();
  ~Ym2413();

  void reset();
  void run_to(int time, StereoSynth& synth);
  void end_frame(int time, StereoSynth& synth);

  void write_address(std::uint8_t value);
  void write_data(std::uint8_t value);

  // The gain, in 256ths, from ymfm's 16-bit samples to the synth.
  void set_gain(int gain);

  void sync_state(emu::StateArchive& archive);

private:
  struct Engine;
  std::unique_ptr<Engine> engine_;
};

} // namespace vitrine::devices
