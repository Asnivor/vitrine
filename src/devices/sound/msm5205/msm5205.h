// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// Oki's MSM5205, which turns 3- or 4-bit ADPCM into sound: the voice of the RM Nimbus. The chip makes its own sampling
// clock, VCK, from its oscillator and asks for a value with each. Written from Oki's data sheet: the 49 steps, each a
// tenth larger than the one before, and the changes of the step; the signal has 12 bits, of which the converter has the
// upper ten.
//
// The machine calls sample() once in sample_clocks() of the oscillator, which is when VCK falls, and gives the program
// its interrupt then.
class Msm5205 {
public:
  // Pins S1, S2 and 4B/3B, as bits 0, 1 and 2.
  void set_mode(std::uint8_t mode) { mode_ = mode & 7; }
  // The oscillator's clocks between samples: 96, 48 or 64. 0 with S1 and S2 both high, when VCK is an input.
  [[nodiscard]] int sample_clocks() const;
  // The RESET pin, which is also how a machine keeps the chip silent.
  void set_reset(bool level) { reset_ = level; }
  void write_data(std::uint8_t value) { data_ = value; }

  // Takes the data and gives the level that the converter goes to, -2048 to 2044.
  int sample();
  [[nodiscard]] int level() const { return signal_ & ~3; }

  void sync_state(emu::StateArchive& archive);

private:
  std::uint8_t mode_ = 5; // 8 kHz from 384 kHz, 4 bits
  std::uint8_t data_ = 0;
  bool reset_ = true;
  int signal_ = 0;
  int step_ = 0;
};

} // namespace vitrine::devices
