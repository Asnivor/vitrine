// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Aaron Giles,Frank Palazzolo
// Derived from: MAME @ db241df3f0 src/devices/sound/astrocde.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/sound/astrocade_io/astrocade_sound.h"

#include <algorithm>
#include <span>

#include "common/least.h"

namespace vitrine::devices {
namespace {

enum Register : std::size_t { kMaster, kToneA, kToneB, kToneC, kVibrato, kVolumeC, kVolumeAB, kNoiseVolume };
constexpr std::uint8_t kNoiseBendsMaster = 0x10; // in kVolumeC: else the vibrato does
constexpr std::uint8_t kNoiseHeard = 0x20;

constexpr int kNoiseCycles = 64; // of the chip's clock, for one step of the noise and vibrato counters
constexpr int kMasterCycles = 256;
constexpr int kFullLevel = 4 * 15; // three tones and the noise, each at its loudest
constexpr int kFullScale = 32767 / 3; // as the other sound chips: room for more than one source

constexpr std::uint8_t reversed(std::uint8_t value) {
  int out = 0;
  for (int bit = 0; bit < 8; ++bit) {
    out |= ((value >> bit) & 1) << (7 - bit);
  }
  return static_cast<std::uint8_t>(out);
}

} // namespace

void AstrocadeSound::Tone::clock(std::uint8_t divider) {
  ++count;
  if (count == 0) {
    high = !high;
    count = static_cast<std::uint8_t>(~divider);
  }
}

void AstrocadeSound::reset(StereoSynth& synth) {
  registers_.fill(0);
  tones_ = {};
  master_ = 0;
  noise_clock_ = 0;
  noise_ = 0;
  vibrato_clock_ = 0;
  output(synth);
}

void AstrocadeSound::set_volume(int percent) { full_ = percent * kFullScale / (100 * kFullLevel); }

int AstrocadeSound::level() const {
  int sum = 0;
  if (tones_[0].high) {
    sum += registers_[kVolumeAB] & 0x0F;
  }
  if (tones_[1].high) {
    sum += registers_[kVolumeAB] >> 4;
  }
  if (tones_[2].high) {
    sum += registers_[kVolumeC] & 0x0F;
  }
  if ((registers_[kVolumeC] & kNoiseHeard) != 0 && (noise_ & 0x4000) != 0) {
    sum += registers_[kNoiseVolume] >> 4;
  }
  return sum;
}

void AstrocadeSound::output(StereoSynth& synth) {
  const std::int32_t now = level() * full_;
  if (now != emitted_) {
    const std::int32_t delta = now - emitted_;
    synth.add_delta(static_cast<std::uint32_t>(std::max(time_, 0)), delta, delta);
    emitted_ = now;
  }
}

void AstrocadeSound::reload_master() {
  // The registers hold a divider in negative logic; what is added to the counter makes the period shorter.
  int count = static_cast<std::uint8_t>(~registers_[kMaster]);
  if ((registers_[kVolumeC] & kNoiseBendsMaster) != 0) {
    count += reversed(static_cast<std::uint8_t>(noise_ >> 7)) & registers_[kNoiseVolume];
  } else {
    // bits 6-7: which of the vibrato counter's top four bits, the fastest first
    const int speed = registers_[kVibrato] >> 6;
    if (((vibrato_clock_ >> speed) & 0x0200) == 0) {
      count += registers_[kVibrato] & 0x3F;
    }
  }
  master_ = static_cast<std::uint8_t>(count);
}

void AstrocadeSound::step(int cycles) {
  noise_clock_ = static_cast<std::uint8_t>(noise_clock_ + cycles);
  if (noise_clock_ >= kNoiseCycles) {
    const int feedback = ~((noise_ >> 14) ^ (noise_ >> 13)) & 1;
    noise_ = static_cast<std::uint16_t>((noise_ << 1 | feedback) & 0x7FFF);
    noise_clock_ = static_cast<std::uint8_t>(noise_clock_ - kNoiseCycles);
    ++vibrato_clock_;
  }
  master_ = static_cast<std::uint8_t>(master_ + cycles);
  if (master_ == 0) {
    reload_master();
    tones_[0].clock(registers_[kToneA]);
    tones_[1].clock(registers_[kToneB]);
    tones_[2].clock(registers_[kToneC]);
  }
}

void AstrocadeSound::run_to(StereoSynth& synth, int time) {
  output(synth); // a volume may have changed
  while (time - time_ >= clock_ticks_) {
    const int cycles = least((time - time_) / clock_ticks_, kMasterCycles - master_, kNoiseCycles - noise_clock_);
    step(cycles);
    time_ += cycles * clock_ticks_;
    output(synth);
  }
}

void AstrocadeSound::sync_state(emu::StateArchive& archive) {
  archive.section("astrocade_sound", 1, [&] {
    archive.sync("time", time_);
    archive.sync_array("registers", std::span(registers_));
    for (Tone& tone : tones_) {
      archive.sync("count", tone.count);
      archive.sync("high", tone.high);
    }
    archive.sync("master", master_);
    archive.sync("noise_clock", noise_clock_);
    archive.sync("noise", noise_);
    archive.sync("vibrato_clock", vibrato_clock_);
    archive.sync("emitted", emitted_);
  });
}

} // namespace vitrine::devices
