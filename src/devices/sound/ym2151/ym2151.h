// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"

#include <cstdint>
#include <memory>

namespace vitrine::devices {

// Yamaha's YM2151 (OPM) with its YM3012 converter: Aaron Giles' ymfm behind Vitrine's timing. Time is the chip's own
// clock, counted from power-on and never reset; the caller names the clock its audio frame started at, in the synth's
// clocks, which are the chip's unless set_synth_clock() says otherwise. Bring the chip up to date with run_to() before
// every access.
class Ym2151 {
public:
  Ym2151();
  ~Ym2151();

  void reset();
  // For a synth at another rate than the chip's: `synth` of its clocks last as long as `chip` of the chip's.
  void set_synth_clock(std::int64_t synth, std::int64_t chip);
  void run_to(std::int64_t clock, StereoSynth& synth, std::int64_t frame_start);

  void write_address(std::uint8_t value);
  void write_data(std::uint8_t value);
  // Bit 7 busy, bits 1 and 0 the timers.
  [[nodiscard]] std::uint8_t status();

  [[nodiscard]] bool interrupt() const;
  // The CT1 and CT2 pins, from register 1Bh: bit 1 is that register's bit 7, bit 0 its bit 6.
  [[nodiscard]] int outputs() const;
  // The clock at which a timer next expires, or INT64_MAX.
  [[nodiscard]] std::int64_t next_event() const;

  // The gain, in 256ths, from ymfm's 16-bit samples to the synth.
  void set_gain(int gain);
  // For a board that adds the two sides up.
  void set_mono(bool mono);

  void sync_state(emu::StateArchive& archive);

private:
  struct Engine;
  std::unique_ptr<Engine> engine_;
};

} // namespace vitrine::devices
