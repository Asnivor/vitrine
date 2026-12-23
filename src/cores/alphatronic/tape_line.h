// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/i8251/i8251.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::alphatronic {

// The logic between the cassette recorder and the 8251: a 1 is two waves of 2400 Hz and a 0 one of 1200 (the Kansas
// City standard's tones, at the full 1200 bits a second). For loading it tells them apart by how long each half wave
// lasts. This also does the 8251's own bits, since the shared chip works in characters.
class TapeLine {
public:
  // step() is called once for this many of clock()'s periods, and clock() for each 1/16 of a bit.
  static constexpr int kStepsPerClock = 26;

  void reset();
  // The recorder's signal, once a step.
  void step(bool signal);
  // The motor is off: nothing is heard.
  void silence();
  // One period of the serial clock.
  void clock(devices::I8251& serial);

  // What the recorder gets.
  [[nodiscard]] bool output() const { return output_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kOneSteps = 6 * kStepsPerClock;      // a half wave of 2400 Hz is 4 clocks, of 1200 Hz 8
  static constexpr int kCarrierSteps = 40 * kStepsPerClock; // no change for as long as this: no tape

  [[nodiscard]] static int clocks_per_bit(const devices::I8251& serial);
  void receive_bit(devices::I8251& serial);
  void send_bit(devices::I8251& serial);

  // loading
  int since_ = kCarrierSteps; // steps since the signal changed
  bool signal_ = false;
  bool line_ = true;
  int receive_place_ = -1; // the bit it is in: 0 the start bit, then the data's, parity's and stop's; -1 idle
  int receive_left_ = 0;   // clocks until its middle
  std::uint8_t receive_data_ = 0;
  // saving
  int send_clock_ = 0;
  std::uint16_t send_data_ = 0;
  int send_left_ = 0; // bits of the character
  bool send_one_ = true;
  bool output_ = false;
};

} // namespace vitrine::cores::alphatronic
