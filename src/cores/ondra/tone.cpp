// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ondra/tone.h"

namespace vitrine::cores::ondra {

void ToneGenerator::select(int tone, devices::StereoSynth& out, std::uint32_t time) {
  if (tone == tone_) {
    return;
  }
  run_until(out, time);
  tone_ = tone;
  position_ = 0;
}

void ToneGenerator::run_until(devices::StereoSynth& out, std::uint32_t time) {
  const std::int64_t end = static_cast<std::int64_t>(time) * kSampleRate;
  const auto period = tone_period(tone_);
  while (next_ < end) {
    const auto at = static_cast<std::uint32_t>(next_ / kSampleRate);
    if (period.empty()) {
      set_level(out, at, 0);
    } else {
      set_level(out, at, period[position_] * volume_ / 100);
      position_ = (position_ + 1) % static_cast<std::uint32_t>(period.size());
    }
    next_ += clock_hz_;
  }
}

void ToneGenerator::end_frame(devices::StereoSynth& out, std::uint32_t frame_clocks) {
  run_until(out, frame_clocks);
  next_ -= static_cast<std::int64_t>(frame_clocks) * kSampleRate;
}

void ToneGenerator::set_level(devices::StereoSynth& out, std::uint32_t time, int level) {
  if (level != level_) {
    out.add_delta(time, level - level_, level - level_);
    level_ = level;
  }
}

void ToneGenerator::sync_state(emu::StateArchive& archive) {
  archive.section("ondra_tone", 1, [&] {
    archive.sync("tone", tone_);
    archive.sync("position", position_);
    archive.sync("next", next_);
    archive.sync("level", level_);
  });
}

} // namespace vitrine::cores::ondra
