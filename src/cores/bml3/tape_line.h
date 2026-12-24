// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/mc6850/mc6850.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <optional>

namespace vitrine::cores::bml3 {

// The two tones between the cassette and the ACIA: 2400 Hz for a one and 1200 Hz for a zero, four and two waves of them
// to a bit at 600 baud, half as many at 1200.

// Turns the tape's half waves back into bits. A change of tone is always between two bits, which keeps it in step.
class TapeReader {
public:
  explicit TapeReader(int clock_hz);

  void reset();
  void set_fast(bool fast) { fast_ = fast; }

  // The tape's level, looked at often: the bit that ended with it, if one did.
  [[nodiscard]] std::optional<bool> run(bool level, std::int64_t clock);
  // The tape is taken on, while the clock stands at `clock`, over the `rest` cycles of a half wave to its end. The level
  // is then `level`.
  [[nodiscard]] std::optional<bool> skip(bool level, std::int64_t rest, std::int64_t clock);

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] std::optional<bool> half_wave(std::int64_t length);

  std::int64_t longest_one_; // half wave of a one, in cycles
  std::int64_t silence_;     // longer than this there is no tone
  bool fast_ = false;
  bool level_ = false;
  bool one_ = true;       // the tone of the last half wave
  int count_ = 0;         // half waves of the bit under way
  std::int64_t edge_ = 0; // when the level last changed
};

// Sends the ACIA's bytes to the tape, with a start bit and two stop bits, and ones between them.
class TapeWriter {
public:
  explicit TapeWriter(int clock_hz);

  void set_fast(bool fast) { fast_ = fast; }
  // Brings the signal up to `clock`, at least a few times in each half wave.
  void run(devices::Mc6850& acia, std::int64_t clock);
  // The tape's motor is off: nothing is sent.
  void rest(std::int64_t clock) { edge_ = clock; }
  [[nodiscard]] bool level() const { return level_; }

  void sync_state(emu::StateArchive& archive);

private:
  void next_bit(devices::Mc6850& acia);

  std::int64_t one_half_wave_;
  bool fast_ = false;
  bool level_ = false;
  bool one_ = true;     // the bit being sent
  int half_waves_ = 0;  // of it to come
  int bits_ = 0;        // of the byte to come, after it
  std::uint32_t shift_ = 0;
  std::int64_t edge_ = 0; // when the level changes next
};

} // namespace vitrine::cores::bml3
