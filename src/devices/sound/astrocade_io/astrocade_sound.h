// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Aaron Giles,Frank Palazzolo
// Derived from: MAME @ db241df3f0 src/devices/sound/astrocde.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// The music processor in the I/O chip of the Bally Astrocade: a master oscillator that three square wave tones
// count, a vibrato and a noise generator that can each bend the master oscillator, and noise as a voice of its own.
class AstrocadeSound {
public:
  // `clock_ticks`: the synth's ticks in one cycle of the chip's clock (the CPU's, 1.79 MHz).
  explicit AstrocadeSound(int clock_ticks) : clock_ticks_(clock_ticks) {}

  void reset(StereoSynth& synth);
  void set_volume(int percent); // 0-100

  // Registers 0-7. Bring the chip up to date first.
  void write(int reg, std::uint8_t value) { registers_[static_cast<std::size_t>(reg & 7)] = value; }
  // Up to `time`, in the synth's ticks since the frame's start.
  void run_to(StereoSynth& synth, int time);
  void end_frame(int frame_ticks) { time_ -= frame_ticks; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Tone {
    std::uint8_t count = 0;
    bool high = false;
    void clock(std::uint8_t divider);
  };

  void step(int cycles);
  void reload_master();
  [[nodiscard]] int level() const;
  void output(StereoSynth& synth);

  int clock_ticks_;
  int full_ = 0; // what one step of a volume register is worth
  int time_ = 0;
  std::array<std::uint8_t, 8> registers_{};
  std::array<Tone, 3> tones_{};
  std::uint8_t master_ = 0;
  std::uint8_t noise_clock_ = 0;
  std::uint16_t noise_ = 0; // a shift register of 15 bits
  std::uint16_t vibrato_clock_ = 0;
  std::int32_t emitted_ = 0;
};

} // namespace vitrine::devices
