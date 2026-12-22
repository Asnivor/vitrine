// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// National Semiconductor LMC1992 tone and volume processor, as fitted to
// the Atari STE. Commands are complete 11-bit Microwire words. The host
// supplies both input streams at Vitrine's 48 kHz output rate.
class Lmc1992 {
public:
  enum Function { kInput, kBass, kTreble, kVolume, kFrontRight, kFrontLeft, kRearRight, kRearLeft };
  void command(unsigned word);
  std::int16_t mix(int channel, int primary, int auxiliary);
  void sync_state(emu::StateArchive& archive);

private:
  std::array<int, 8> controls_{1, 6, 6, 40, 20, 20, 20, 20};
  std::array<int, 2> bass_{};
  std::array<int, 2> treble_{};
  int gain_[2]{65536, 65536};
  void update_gain();
};
} // namespace vitrine::devices
