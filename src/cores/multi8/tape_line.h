// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/i8251/i8251.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::multi8 {

// The logic between the cassette recorder and the 8251: a 1 on the tape is waves of 2400 Hz and a 0 waves of 1200 Hz,
// at 600 baud or 1200. For loading it tells them apart by how long each half wave lasts; the 8251 has no clock from
// the tape and samples the line at 16 times the bits' rate, which the timer gives it. This also does the 8251's own
// bits, since the shared chip works in characters.
class TapeLine {
public:
  // How often step() is called.
  static constexpr int kStepHz = 499'200;

  void reset();
  // The recorder's signal, once a step.
  void step(bool signal);
  // The motor is off, or the plug is out.
  void silence();
  // One period of the serial clock, 16 to a bit.
  void clock(devices::I8251& serial);
  void set_fast(bool fast) { fast_ = fast; } // 1200 baud

  [[nodiscard]] bool carrier() const { return since_ < kCarrierSteps; }
  // What the recorder gets.
  [[nodiscard]] bool output() const { return output_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kOneSteps = kStepHz / 3400;    // a half wave of 2400 Hz is shorter than this
  static constexpr int kCarrierSteps = kStepHz / 400; // no signal changes for as long as this without a tape

  void receive_bit(devices::I8251& serial);
  void send_bit(devices::I8251& serial);

  // loading
  int since_ = kCarrierSteps; // steps since the signal changed
  bool signal_ = false;
  bool line_ = true;
  int receive_place_ = -1; // the bit it is in: 0 the start bit, 9 the stop bit; -1 idle
  int receive_left_ = 0;   // clocks until its middle
  std::uint8_t receive_data_ = 0;
  // saving
  std::uint8_t send_clock_ = 0;
  std::uint16_t send_data_ = 0;
  int send_left_ = 0; // bits of the character
  bool send_one_ = true;
  bool output_ = false;
  bool fast_ = false;
};

} // namespace vitrine::cores::multi8
