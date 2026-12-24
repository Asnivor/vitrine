// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ibmpc/keyboard.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::applix {

// The way from the 1616's keyboard, a PC XT's, to its 6522: the clock and data lines go to CB1 and CB2, and a counter
// keeps the start bits' pulses back so that the chip's shift register gets the eight bits of the code. The program
// clears the counter after each code; until it has, more bits would be lost.
//
// Step it once for each cycle of the 6522's clock.
class KeyboardLine {
public:
  static constexpr int kClockHz = 750'000;

  explicit KeyboardLine(ibmpc::Keyboard& keyboard) : keyboard_(keyboard) {}

  void reset(std::int64_t cycles);
  // PA6: the keyboard's clock line held low, which resets it.
  void set_clock(bool high, std::int64_t cycles);
  // PA7: low clears the counter.
  void set_counting(bool on);
  void step(std::int64_t cycles);

  [[nodiscard]] bool cb1() const { return cb1_; }
  [[nodiscard]] bool cb2() const { return cb2_; }

  void sync_state(emu::StateArchive& archive);

private:
  ibmpc::Keyboard& keyboard_;
  int code_ = 0;
  int bits_left_ = 0;
  int phase_ = 0;   // in the bit
  int resting_ = 0; // until the keyboard sends the next code
  bool counting_ = false;
  bool cb1_ = false;
  bool cb2_ = false;
};

} // namespace vitrine::cores::applix
