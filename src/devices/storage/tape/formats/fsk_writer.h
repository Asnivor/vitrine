// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>

namespace vitrine::devices {

// Writes a tape's signal as the Kansas City family of cassette formats has it: each bit so many half waves of one of
// two tones, and each byte a zero, its bits from the lowest, and one or more ones.
class FskWriter {
public:
  struct Tone {
    int half_wave = 0; // in the tape formats' clock of 3.5 MHz
    int count = 0;     // half waves to a bit
  };

  FskWriter(TapeBlock& block, Tone zero, Tone one, int stop_bits)
      : block_(block), zero_(zero), one_(one), stop_bits_(stop_bits) {}

  void bit(bool one) {
    const Tone& tone = one ? one_ : zero_;
    for (int number = 0; number < tone.count; ++number) {
      block_.add_period(tone.half_wave, high_);
      high_ = !high_;
    }
  }
  void ones(int count) {
    for (int number = 0; number < count; ++number) {
      bit(true);
    }
  }
  void byte(std::uint8_t value) {
    bit(false);
    for (int number = 0; number < 8; ++number) {
      bit(((value >> number) & 1) != 0);
    }
    ones(stop_bits_);
  }

private:
  TapeBlock& block_;
  Tone zero_;
  Tone one_;
  int stop_bits_;
  bool high_ = false;
};

} // namespace vitrine::devices
