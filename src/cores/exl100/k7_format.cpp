// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/exl100/k7_format.h"

namespace vitrine::cores::exl100 {
namespace {
constexpr int kZeroHalfPeriod = 1429; // 1225 Hz for half a cycle, in 3.5 MHz tape T-states
constexpr int kOneHalfPeriod = 714;   // 2450 Hz
}

bool is_exelvision_k7(std::span<const std::uint8_t> image) {
  // Not a WAV, CSW or TZX (those carry signatures), and every Exelvision K7 opens with its 0x55
  // leader; require a good run of it so a plain .tap that happens to start with 0x55 is not taken.
  return image.size() >= 256 && image[0] == 0x55 && image[1] == 0x55 && image[2] == 0x55 &&
         image[3] == 0x55 && image[0x20] == 0x55;
}

std::vector<devices::TapeBlock> read_exelvision_k7(std::span<const std::uint8_t> image) {
  devices::TapeBlock block;
  block.type = devices::TapeBlockType::TurboSpeedData;
  block.data.assign(image.begin(), image.end());
  block.initial_level = true;
  block.periods.reserve(image.size() * 8 * 4);
  for (const std::uint8_t byte : image) {
    for (int bit = 7; bit >= 0; --bit) {
      const int half = ((byte >> bit) & 1) != 0 ? kOneHalfPeriod : kZeroHalfPeriod;
      // Each bit is two cycles of the tone: four half-periods, toggling each time.
      for (int half_index = 0; half_index < 4; ++half_index) {
        block.add_period(half, (half_index % 2) == 0);
      }
    }
  }
  block.add_period(kZeroHalfPeriod, true); // a moment of the leader's level after the last byte
  return {std::move(block)};
}

} // namespace vitrine::cores::exl100
