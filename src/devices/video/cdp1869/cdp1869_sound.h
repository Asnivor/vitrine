// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <cstdint>

namespace vitrine::devices {

// The sound generator inside the CDP1869: a square wave and white noise, each with sixteen levels, added together.
//
// The tone is the CPU clock by 512, by one of eight octaves and by the divider plus one. The noise comes from a
// 17-stage shift register, clocked from one of eight rates. Both registers are written through the address bus.
//
// Time is in half CPU clocks, the shortest step either has. The machine calls run_until() before every change, and at
// the frame's end end_frame().
//
// Source: RCA's CDP1869C datasheet; the noise register's taps and seed as MAME's cdp1869.cpp has them (BSD-3-Clause,
// Curt Coder), as behaviour.
class Cdp1869Sound {
public:
  static constexpr int kLevels = 15;

  // OUT 4: bits 0-3 level, 4-6 octave, 7 off, 8-14 divider.
  void write_tone(std::uint16_t address) {
    tone_level_ = (address & 0x80) != 0 ? 0 : address & 0x0F;
    tone_half_period_ = (std::int64_t{512} >> ((address >> 4) & 7)) * (((address >> 8) & 0x7F) + 1);
    next_tone_ = std::min(next_tone_, now_ + tone_half_period_);
  }
  // OUT 5's upper byte: bits 8-11 level, 12-14 rate, 15 off.
  void write_noise(std::uint16_t address) {
    noise_level_ = (address & 0x8000) != 0 ? 0 : (address >> 8) & 0x0F;
    noise_period_ = std::int64_t{4096} >> ((address >> 12) & 7);
    next_noise_ = std::min(next_noise_, now_ + noise_period_);
  }
  // What a level is worth; the wave goes that far either side of silence.
  void set_amplitude(int amplitude) { amplitude_ = amplitude; }
  void reset() {
    tone_level_ = 0;
    noise_level_ = 0;
  }

  // `time` is in CPU clocks into the frame.
  void run_until(StereoSynth& synth, std::uint32_t time) { advance(synth, std::int64_t{time} * 2); }
  void end_frame(StereoSynth& synth, std::uint32_t length) {
    const std::int64_t frame = std::int64_t{length} * 2;
    advance(synth, frame - 1);
    now_ = 0;
    next_tone_ -= frame;
    next_noise_ -= frame;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("CDP1869_sound", 1, [&] {
      archive.sync("tone_level", tone_level_);
      archive.sync("tone_half_period", tone_half_period_);
      archive.sync("noise_level", noise_level_);
      archive.sync("noise_period", noise_period_);
      archive.sync("tone_high", tone_high_);
      archive.sync("noise", noise_);
      archive.sync("amplitude", amplitude_);
      archive.sync("level", level_);
      archive.sync("now", now_);
      archive.sync("next_tone", next_tone_);
      archive.sync("next_noise", next_noise_);
    });
  }

private:
  static constexpr std::uint32_t kNoiseSeed = 0x08144;
  static constexpr std::uint32_t kNoiseTaps = 0x17619; // stages 0, 3, 4, 9, 10, 12, 13, 14 and 16
  static constexpr std::uint32_t kNoiseBits = 0x1FFFF;
  // A wave shorter than this is over 40 kHz, which no television's sound passes: it is left out, its time kept.
  static constexpr std::int64_t kShortestHalfPeriod = 64;

  void advance(StereoSynth& synth, std::int64_t end) {
    if (tone_half_period_ < kShortestHalfPeriod && next_tone_ <= end) {
      const std::int64_t edges = (end - next_tone_) / tone_half_period_ + 1;
      next_tone_ += edges * tone_half_period_;
      tone_high_ = tone_high_ != ((edges & 1) != 0);
    }
    while (next_tone_ <= end || next_noise_ <= end) {
      const std::int64_t edge = std::min(next_tone_, next_noise_);
      if (next_tone_ == edge) {
        tone_high_ = !tone_high_;
        next_tone_ += tone_half_period_;
      }
      if (next_noise_ == edge) {
        clock_noise();
        next_noise_ += noise_period_;
      }
      step(synth, static_cast<std::uint32_t>(edge / 2));
    }
    now_ = end;
    step(synth, static_cast<std::uint32_t>(end / 2));
  }
  void clock_noise() {
    std::uint32_t taps = noise_ & kNoiseTaps;
    std::uint32_t parity = 0;
    while (taps != 0) {
      parity ^= 1;
      taps &= taps - 1;
    }
    noise_ = ((noise_ << 1) | parity) & kNoiseBits;
  }
  void step(StereoSynth& synth, std::uint32_t time) {
    const int tone = tone_half_period_ < kShortestHalfPeriod ? 0 : tone_level_ * (tone_high_ ? 1 : -1);
    const int noise = noise_level_ * ((noise_ & 1) != 0 ? 1 : -1);
    const int level = (tone + noise) * amplitude_;
    synth.add_delta(time, level - level_, level - level_);
    level_ = level;
  }

  int tone_level_ = 0;
  std::int64_t tone_half_period_ = 512;
  int noise_level_ = 0;
  std::int64_t noise_period_ = 4096;
  bool tone_high_ = false;
  std::uint32_t noise_ = kNoiseSeed;
  int amplitude_ = 0;
  int level_ = 0; // last given to the synth
  std::int64_t now_ = 0;
  std::int64_t next_tone_ = 512;
  std::int64_t next_noise_ = 4096;
};

} // namespace vitrine::devices
