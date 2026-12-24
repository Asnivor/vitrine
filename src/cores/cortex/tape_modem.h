// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::cortex {

// The logic between the Cortex's second TMS9902 and its cassette recorder, from the circuit in Electronics Today
// International, December 1982. A one is a wave of 2400 Hz and a zero one of 1200 Hz, both from a 4800 Hz oscillator
// that also gives the bell its note.
//
// Playing back, a rising edge starts a monostable of 312.5 us, and the level as it ends tells the two waves apart.
class TapeModem {
public:
  static constexpr int kOscillatorHz = 4800;

  explicit TapeModem(int clock_hz) : monostable_(static_cast<int>(std::int64_t{clock_hz} * 3125 / 10'000'000)) {}

  // Each cycle of the oscillator, with the line from the UART.
  void oscillate(bool mark);
  [[nodiscard]] bool tone() const { return tone_; }     // 2400 Hz
  [[nodiscard]] bool record() const { return record_; } // to the recorder

  // The recorder's level at a time, and what the UART gets for it.
  bool playback(bool level, std::int64_t now);
  void silence() { line_ = true; }

  void sync_state(emu::StateArchive& archive);

private:
  int monostable_;
  bool tone_ = false;
  bool record_ = false;
  bool level_ = false;
  bool timing_ = false;
  std::int64_t sample_at_ = 0;
  bool line_ = true;
};

} // namespace vitrine::cores::cortex
