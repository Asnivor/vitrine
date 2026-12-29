// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/component/audio/t6w28/
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// Toshiba's T6W28, an SN76489 for two ears: three square waves and noise, each with a loudness on either side, and two
// places to write to. The left one sets the tones, the right one the noise.
class T6w28 {
public:
  static constexpr int kTickClocks = 32; // of the Neo Geo Pocket's 6.144 MHz
  static constexpr int kLoudest = 6000;  // one voice

  struct Level {
    int left = 0;
    int right = 0;
    bool operator==(const Level&) const = default;
  };

  void power_on();
  void write_left(std::uint8_t value);
  void write_right(std::uint8_t value);
  void tick();
  [[nodiscard]] Level level() const;

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kVoices = 4, kNoise = 3;

  struct Voice {
    std::uint16_t period = 0;
    std::uint16_t counter = 0;
    std::uint8_t left = 15; // how much quieter; 15 is silence
    std::uint8_t right = 15;
    bool high = false;
  };

  void put_period(Voice& voice, std::uint8_t value);

  std::array<Voice, kVoices> voices_{}; // the last is the noise, whose period is its own
  std::uint8_t latch_ = 0;              // the last value with bit 7
  std::uint8_t noise_ = 0;              // its rate, and in bit 2 whether it is white
  std::uint16_t shifter_ = 0;
  bool halved_ = false;
};

} // namespace vitrine::devices
