// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"

#include <cstdint>
#include <memory>

namespace vitrine::devices {

// The FM part of Konami's VRC7: six voices of Yamaha's YM2413 with fifteen instruments of Konami's. It is Aaron Giles'
// ymfm behind Vitrine's timing. Time is in cycles of the Famicom's processor since the start of the frame; the chip's
// own crystal has twice as many. Bring the chip up to date with run_to() before a data write.
class Vrc7 {
public:
  Vrc7();
  ~Vrc7();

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
