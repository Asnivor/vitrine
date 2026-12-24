// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::boards {

// The KIM-1's tape receiver: an LM565 phase-locked loop and an LM311 comparator that say which of two tones is on the
// tape. The board's trimmer sets the loop's middle between them (the User Manual's appendix E: 3700 Hz and 2400 Hz).
//
// The loop follows the average of the last waves, so a wave that is off doesn't show: here the length of each whole
// wave is averaged with the ones before it, and with no waves at all the output stays as it was.
class KimReceiver {
public:
  // The tape's level, each cycle of the 1 MHz clock.
  void sample(bool level, std::int64_t now) {
    if (level == level_) {
      return;
    }
    level_ = level;
    if (!level) {
      return;
    }
    const std::int64_t period = now - rise_;
    rise_ = now;
    if (period > kLongest) {
      return;
    }
    average_ += (static_cast<int>(period) * kScale - average_) / 2;
    low_tone_ = average_ > kMiddle * kScale;
  }

  // True while the low tone is there.
  [[nodiscard]] bool low_tone() const { return low_tone_; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("kim_receiver", 1, [&] {
      archive.sync("level", level_);
      archive.sync("rise", rise_);
      archive.sync("average", average_);
      archive.sync("low_tone", low_tone_);
    });
  }

private:
  static constexpr int kMiddle = 337;   // microseconds: between waves of 270 and of 417, nearer in frequency
  static constexpr int kLongest = 1000; // a pause, not a wave
  static constexpr int kScale = 16;

  bool level_ = false;
  std::int64_t rise_ = 0;
  int average_ = 0;
  bool low_tone_ = false;
};

} // namespace vitrine::cores::boards
