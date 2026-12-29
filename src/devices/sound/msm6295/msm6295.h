// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Oki's MSM6295: four voices of 4-bit ADPCM out of a ROM of 256K, which begins with a table of 127 phrases. Written
// from Oki's data sheet; the steps are the MSM5205's.
//
// The machine calls sample() once in sample_clocks() of the chip's clock.
class Msm6295 {
public:
  static constexpr int kPeak = 8192; // of the four voices together

  // The chip doesn't own its ROM; nothing is there past the span's end.
  void set_samples(std::span<const std::uint8_t> samples) { samples_ = samples; }
  // The SS pin: a sample is 132 clocks if it's high and 165 if it's low.
  void set_fast(bool fast) { fast_ = fast; }
  [[nodiscard]] int sample_clocks() const { return fast_ ? 132 : 165; }

  void reset();
  // A byte with bit 7 names a phrase; the next one says on which voices it is to be played, in its upper half, and how
  // loud. One without bit 7 stops voices.
  void write(std::uint8_t value);
  // Bits 0 to 3: the voices that play.
  [[nodiscard]] std::uint8_t status() const;

  // The next level of the four together, -kPeak to kPeak.
  int sample();

  void sync_state(emu::StateArchive& archive);

private:
  struct Voice {
    std::uint32_t at = 0;  // in half bytes
    std::uint32_t end = 0; // the last byte's second half
    int signal = 0;
    int step = 0;
    int loudness = 0; // in 32nds
    bool plays = false;
  };

  [[nodiscard]] std::uint8_t read(std::uint32_t address) const;
  void start(Voice& voice, int attenuation) const;

  std::span<const std::uint8_t> samples_;
  std::array<Voice, 4> voices_{};
  int phrase_ = -1; // that waits for its second byte
  bool fast_ = true;
};

} // namespace vitrine::devices
