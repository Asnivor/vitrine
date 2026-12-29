// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Barry Rodewald
// Derived from: MAME @ db241df3f0 src/devices/sound/okim6258.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"

#include <cstdint>

namespace vitrine::devices {

// Oki's MSM6258 ADPCM converter, playing 4-bit data. Time is the caller's sound clock, counted from power-on; the
// sample period is given in it, because machines switch the chip's oscillator and divider. The latch and the DMA request
// are this chip's own: a byte is taken every second sample, and the request stands until the next byte is written.
class Msm6258 {
public:
  void reset();

  // Clocks of the sound clock between samples (the chip's oscillator divided by 1024, 768 or 512).
  void set_period(int clocks);
  // Bit 0 stop, bit 1 play, bit 2 record.
  void write_control(std::uint8_t value);
  void write_data(std::uint8_t value);
  // Bit 7 clear while playing; bit 6 always set.
  [[nodiscard]] std::uint8_t status() const;
  [[nodiscard]] bool data_request() const { return request_; }

  void run_to(std::int64_t clock, StereoSynth& synth, std::int64_t frame_start);
  // The clock of the next sample, or INT64_MAX when idle.
  [[nodiscard]] std::int64_t next_event() const;

  // Which channels hear it, and the gain in 256ths from 16-bit full scale.
  void set_output(bool left, bool right, int gain);

  void sync_state(emu::StateArchive& archive);

private:
  void decode(int nibble);
  void emit(std::int64_t clock, StereoSynth& synth, std::int64_t frame_start);

  std::int64_t time_ = 0;
  std::int64_t next_sample_ = 0;
  int period_ = 256;
  int signal_ = 0;
  int step_ = 0;
  int left_level_ = 0;
  int right_level_ = 0;
  int gain_ = 256;
  std::uint8_t latch_ = 0;
  std::uint8_t current_ = 0;
  bool high_nibble_ = false;
  bool playing_ = false;
  bool recording_ = false;
  bool request_ = false;
  bool left_ = true;
  bool right_ = true;
};

} // namespace vitrine::devices
