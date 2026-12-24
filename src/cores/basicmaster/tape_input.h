// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/deck/tape_deck.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <optional>

namespace vitrine::cores::basicmaster {

// The cassette's demodulator: the processor sees which of the two tones is on the tape, 2400 Hz for a one and 1200 Hz
// for a zero, rather than the signal itself.
class TapeInput {
public:
  explicit TapeInput(int clock_hz);

  void reset();
  // Follows the signal. Call it at least a few times in each half wave.
  void run(bool level, std::int64_t clock);
  [[nodiscard]] bool one() const { return one_; }

  // The tape in a hurry: takes the next byte, sent at 300 baud, straight from the tape's edges. The tape is left in the
  // middle of the byte's first stop bit, as the ROM's routine would. Nothing: the tape ran out.
  [[nodiscard]] std::optional<std::uint8_t> take_byte(devices::TapeDeck& deck, std::int64_t clock) const;

  void sync_state(emu::StateArchive& archive);

private:
  // The half wave at the head of the tape, moved past it.
  [[nodiscard]] static std::optional<std::int64_t> take_half_wave(devices::TapeDeck& deck, std::int64_t clock);

  std::int64_t longest_one_; // half wave of a one, in cycles
  std::int64_t bit_;         // four times its length
  bool level_ = false;
  bool one_ = true;
  std::int64_t edge_ = 0; // when the level last changed
};

} // namespace vitrine::cores::basicmaster
