// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// The SM8521's sound: two channels that each play 32 steps of four bits, one of noise, and a converter of eight bits
// that the program can also write to itself. Its registers are 40h to 4Eh and 60h to 7Fh.
class Sm8521Sound {
public:
  void power_on();

  // Clocks of the main crystal.
  void advance(int clocks);
  // How many of them until level() may be another.
  [[nodiscard]] int until_change() const;
  // What the converter gives, 0 to 255; 128 is the middle of the waves, and what we give while it is off.
  [[nodiscard]] int level() const;

  [[nodiscard]] std::uint8_t read(unsigned index) const;
  void write(unsigned index, std::uint8_t value);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kNoise = 2;

  struct Channel {
    std::uint8_t volume = 0; // of 32
    std::uint16_t period = 0;
    std::int32_t counted = 0;
  };

  [[nodiscard]] bool runs(std::size_t channel) const { return (control_ >> channel & 1) != 0; }

  std::uint8_t control_ = 0;
  std::uint8_t direct_ = 0;
  std::array<Channel, 3> channels_{};
  std::array<std::array<std::uint8_t, 16>, 2> waves_{};
  std::array<std::uint8_t, 2> steps_{};
  std::uint16_t noise_ = 1;
};

} // namespace vitrine::devices
