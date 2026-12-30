// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Barry Rodewald
// Derived from: MAME @ db241df3f0 src/devices/sound/okim6258.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/sound/msm6258/msm6258.h"

#include <algorithm>
#include <array>
#include <limits>

namespace vitrine::devices {
namespace {

// floor(16 x 1.1^n), written out so that no platform's pow() can differ.
constexpr std::array<int, 49> kSteps{
    16,  17,  19,  21,  23,  25,  28,  31,  34,  37,  41,  45,  50,  55,  60,  66,  73,
    80,  88,  97,  107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371,
    408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552};

constexpr std::array<int, 8> kStepChange{-1, -1, -1, -1, 2, 4, 6, 8};

// The accumulator is 12 bits, the range the 49 steps are made for; the converter shows its top 10.
constexpr int kSignalMax = 2047;
constexpr int kSignalMin = -2048;
constexpr int kStartSignal = -2;

} // namespace

void Msm6258::reset() {
  signal_ = kStartSignal;
  step_ = 0;
  playing_ = false;
  recording_ = false;
  request_ = false;
  high_nibble_ = false;
  latch_ = 0;
  current_ = 0;
}

void Msm6258::set_period(int clocks) { period_ = std::max(1, clocks); }

void Msm6258::write_control(std::uint8_t value) {
  if ((value & 0x01) != 0) {
    // The output stays where it was (Inside X68000, p. 294): the next start puts it back to the middle.
    playing_ = false;
    recording_ = false;
    request_ = false;
    return;
  }
  if ((value & 0x02) != 0 && !playing_) {
    playing_ = true;
    signal_ = kStartSignal;
    step_ = 0;
    high_nibble_ = false;
    next_sample_ = time_ + period_;
    request_ = true;
  }
  if ((value & 0x04) != 0 && !playing_ && !recording_) {
    recording_ = true;
    high_nibble_ = false;
    next_sample_ = time_ + period_;
  }
}

void Msm6258::write_data(std::uint8_t value) {
  latch_ = value;
  request_ = false;
}

std::uint8_t Msm6258::status() const { return playing_ ? 0x40 : 0xC0; }

void Msm6258::decode(int nibble) {
  const int step = kSteps[static_cast<std::size_t>(step_)];
  int change = step / 8;
  if ((nibble & 4) != 0) {
    change += step;
  }
  if ((nibble & 2) != 0) {
    change += step / 2;
  }
  if ((nibble & 1) != 0) {
    change += step / 4;
  }
  signal_ = std::clamp(signal_ + ((nibble & 8) != 0 ? -change : change), kSignalMin, kSignalMax);
  step_ = std::clamp(step_ + kStepChange[static_cast<std::size_t>(nibble & 7)], 0, 48);
}

void Msm6258::emit(std::int64_t clock, StereoSynth& synth, std::int64_t frame_start) {
  const int level = (signal_ & ~3) * 16 * gain_ / 256;
  const int left = left_ ? level : 0;
  const int right = right_ ? level : 0;
  const std::int64_t at = std::max<std::int64_t>(0, clock - frame_start);
  synth.add_delta(static_cast<std::uint32_t>(at), left - left_level_, right - right_level_);
  left_level_ = left;
  right_level_ = right;
}

void Msm6258::run_to(std::int64_t clock, StereoSynth& synth, std::int64_t frame_start) {
  // A change of pan or a restart since the last call.
  emit(time_, synth, frame_start);
  while ((playing_ || recording_) && next_sample_ <= clock) {
    if (playing_) {
      if (!high_nibble_) {
        // With nothing new written, the last byte is played again.
        current_ = latch_;
        request_ = true;
      }
      decode(high_nibble_ ? current_ >> 4 : current_ & 15);
      emit(next_sample_, synth, frame_start);
    } else if (high_nibble_) {
      request_ = true;
    }
    high_nibble_ = !high_nibble_;
    next_sample_ += period_;
  }
  time_ = std::max(time_, clock);
}

std::int64_t Msm6258::next_event() const {
  return playing_ || recording_ ? next_sample_ : std::numeric_limits<std::int64_t>::max();
}

void Msm6258::set_output(bool left, bool right, int gain) {
  left_ = left;
  right_ = right;
  gain_ = gain;
}

void Msm6258::sync_state(emu::StateArchive& archive) {
  archive.section("msm6258", 1, [&] {
    archive.sync("time", time_);
    archive.sync("next_sample", next_sample_);
    archive.sync("period", period_);
    archive.sync("signal", signal_);
    archive.sync("step", step_);
    archive.sync("left_level", left_level_);
    archive.sync("right_level", right_level_);
    archive.sync("gain", gain_);
    archive.sync("latch", latch_);
    archive.sync("current", current_);
    archive.sync("high_nibble", high_nibble_);
    archive.sync("playing", playing_);
    archive.sync("recording", recording_);
    archive.sync("request", request_);
    archive.sync("left", left_);
    archive.sync("right", right_);
  });
}

} // namespace vitrine::devices
