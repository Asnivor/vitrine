// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/recording/tape_recording.h"

#include <cstdint>

namespace vitrine::cores::segaai {

// Where on a recording each count of the drive's reel is. The machine finds everything on a tape by that count, from 0
// at the tape's beginning, but a recording has no counts, and begins somewhere else on each tape.
//
// The English tapes say in their data at which count they are, all through the tape, which gives the reel's turning
// (the count slows as the tape builds up on it). Kumon's were made on another recorder, 6% faster; they have a
// directory that the ROM looks for at count 66, and their first file at count 96.
struct TapeLayout {
  std::int64_t start = 0; // the sample where the tape begins and the count is 0; it may be before the recording's first
  int stretch = 100;      // the time that a count takes, in hundredths of the English tapes'
  bool certain = false;   // from the tape's own data, not from what the others are like

  // The sample at which the reel reaches a count.
  [[nodiscard]] std::int64_t sample_at(std::int64_t count, int rate) const;
};

// Listens to the first two minutes.
[[nodiscard]] TapeLayout find_layout(devices::TapeRecording& recording);

} // namespace vitrine::cores::segaai
