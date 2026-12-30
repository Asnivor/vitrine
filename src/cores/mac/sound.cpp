// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont, O. Galibert
// Derived from: MAME @ db241df3f0
//               src/mame/apple/mac128.cpp (snd_push and update_volume: the pulse and the filters), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/mac/sound.h"

#include <algorithm>
#include <span>

namespace vitrine::cores::mac {
namespace {

// The counter counts a byte's complement up to 255, then its output stays high for the rest of the 352-clock line.
constexpr int kCounterEnd = 0xff;
// A resting line (a byte of 0x80) is low for 127 clocks and high for 225. The output's two levels are set about that
// mean, so that a change of volume in silence makes no step, as behind the board's coupling capacitors.
constexpr int kHighLevel = 127;
constexpr int kLowLevel = -225;
// Thousandths of the loudest, from the resistors that PA0 to PA2 switch into the amplifier's input: 470K always,
// and 470K, 150K and 68K.
constexpr int kVolume[8] = {83, 167, 344, 428, 658, 741, 917, 1000};
constexpr int kScale = 110;  // the loudest full swing stays inside 16 bits

// The Sallen-Key low-pass filter (4,939 Hz, Q 0.729), and the amplifier's own (200K and 220 pF: 3,617 Hz), at
// 48 kHz, in 28 fractional bits. Integers, so that every platform gives the same samples.
constexpr int kFraction = 28;
constexpr std::int64_t kSquareInput = 19172081;
constexpr std::int64_t kSquareOutput1 = -303254266;
constexpr std::int64_t kSquareOutput2 = 111507132;
constexpr std::int64_t kSingleInput = 52174275;
constexpr std::int64_t kSingleOutput = -164086905;
constexpr int kGuardBits = 8;  // kept below a sample's units inside the filters

} // namespace

Sound::Sound(int clock) { synth_.set_rates(clock, emu::kAudioSampleRate); }

void Sound::reset() {
  // the output falls; its filters run on
  rise_ = kNever;
  high_ = false;
  enabled_ = false;
}

void Sound::load(std::uint8_t value, std::uint64_t time) {
  run(time);
  high_ = enabled_ && value == kCounterEnd;
  rise_ = enabled_ && value != kCounterEnd ? time + static_cast<std::uint64_t>(kCounterEnd - value) : kNever;
  set_level(time);
}

void Sound::set_enabled(bool on, std::uint64_t time) {
  if (on == enabled_) {
    return;
  }
  run(time);
  enabled_ = on;
  high_ = false;
  // held in reset the counter is at 0, and it counts from there when it is let go
  rise_ = on ? time + kCounterEnd : kNever;
  set_level(time);
}

void Sound::set_volume(int volume, std::uint64_t time) {
  if (volume == volume_) {
    return;
  }
  run(time);
  volume_ = static_cast<std::uint8_t>(volume);
  set_level(time);
}

void Sound::run(std::uint64_t time) {
  if (rise_ <= time) {
    high_ = true;
    const std::uint64_t rise = rise_;
    rise_ = kNever;
    set_level(rise);
  }
}

void Sound::set_level(std::uint64_t time) {
  const int level = (high_ ? kHighLevel : kLowLevel) * kScale * kVolume[volume_] / 1000;
  if (level != level_) {
    const auto offset = static_cast<std::uint32_t>(time > start_ ? time - start_ : 0);
    synth_.add_delta(offset, level - level_, level - level_);
    level_ = level;
  }
}

std::int16_t Sound::filter(std::int16_t sample) {
  auto& [in1, in2, out1, out2, single_in, single_out] = history_;
  const std::int64_t in = static_cast<std::int64_t>(sample) << kGuardBits;
  const std::int64_t square =
      (kSquareInput * (in + 2 * in1 + in2) - kSquareOutput1 * out1 - kSquareOutput2 * out2) >> kFraction;
  in2 = in1;
  in1 = in;
  out2 = out1;
  out1 = square;
  single_out = (kSingleInput * (square + single_in) - kSingleOutput * single_out) >> kFraction;
  single_in = square;
  return static_cast<std::int16_t>(std::clamp<std::int64_t>(single_out >> kGuardBits, INT16_MIN, INT16_MAX));
}

emu::AudioView Sound::end_frame(std::uint64_t start, std::uint64_t end) {
  run(end);
  const auto raw = synth_.end_frame(static_cast<std::uint32_t>(end - start));
  start_ = end;
  samples_.resize(raw.size());
  for (std::size_t i = 0; i + 1 < raw.size(); i += 2) {
    samples_[i] = filter(raw[i]);
    samples_[i + 1] = samples_[i];
  }
  emu::AudioView view{};
  view.samples = samples_;
  return view;
}

void Sound::sync_state(emu::StateArchive& archive) {
  archive.section("MacSound", 1, [&] {
    synth_.sync_state(archive);
    archive.sync("Start", start_);
    archive.sync("Rise", rise_);
    archive.sync("High", high_);
    archive.sync("Enabled", enabled_);
    archive.sync("Volume", volume_);
    archive.sync("Level", level_);
    archive.sync_array("Filters", std::span(history_));
  });
}

} // namespace vitrine::cores::mac
