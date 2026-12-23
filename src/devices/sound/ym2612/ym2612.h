// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"

#include <cstdint>
#include <memory>

namespace vitrine::devices {

// Yamaha's YM2612 (OPN2) and its CMOS version YM3438: Aaron Giles' ymfm behind Vitrine's timing. Time is the chip's own
// clock, counted from power-on and never reset; the caller names the clock its audio frame started at, so the synth must
// be clocked at the chip's rate. Bring the chip up to date with run_to() before every access.
class Ym2612 {
public:
  // The two differ in their converters: the YM2612's has the step round zero.
  enum class Part : std::uint8_t { kYm2612, kYm3438 };
  explicit Ym2612(Part part);
  ~Ym2612();

  void reset();
  void run_to(std::int64_t clock, StereoSynth& synth, std::int64_t frame_start);

  // Bank 0 has the common registers and channels 1 to 3, bank 1 channels 4 to 6.
  void write_address(int bank, std::uint8_t value);
  void write_data(int bank, std::uint8_t value);
  // Bit 7 busy, bits 1 and 0 the timers.
  [[nodiscard]] std::uint8_t status();

  [[nodiscard]] bool interrupt() const;
  // The clock at which a timer next expires, or INT64_MAX.
  [[nodiscard]] std::int64_t next_event() const;

  // The gain, in 256ths, from ymfm's 16-bit samples to the synth.
  void set_gain(int gain);

  void sync_state(emu::StateArchive& archive);

private:
  struct Engine;
  std::unique_ptr<Engine> engine_;
};

} // namespace vitrine::devices
