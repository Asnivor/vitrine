// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// The Virtual Boy's sound: five voices that play waves of 32 steps, the last of which can slide or shake its pitch, and
// one of noise. The chip puts out a sample every 480 of the machine's clocks, and we work it out sample by sample.
class VboyVsu {
public:
  static constexpr int kSampleClocks = 480;
  static constexpr int kLargest = 685; // a side's level: 0 to here

  struct Level {
    int left = 0;
    int right = 0;
  };

  void reset();
  // Eleven bits of address count. The chip can't be read.
  void write(std::uint32_t address, std::uint8_t value);
  // The next sample.
  [[nodiscard]] Level sample();

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kVoices = 6;
  static constexpr std::size_t kWaves = 5;
  static constexpr std::size_t kSteps = 32;
  static constexpr std::size_t kSweeping = 4; // the voice that can
  static constexpr std::size_t kNoise = 5;

  struct Voice {
    bool on = false;
    bool stops = false;        // by itself, after `length`
    std::uint8_t length = 0;   // in units of 3.84 ms, less one
    std::uint8_t left = 0;     // 0 to 15
    std::uint8_t right = 0;    // the same
    std::uint16_t written = 0; // the pitch, as the program gave it
    std::uint16_t pitch = 0;   // and as it is now
    std::uint8_t start_volume = 0;
    std::uint8_t volume = 0; // the envelope's
    std::uint8_t envelope = 0;
    std::uint8_t control = 0;
    std::uint8_t wave = 0;
    std::uint8_t step = 0;
    std::uint16_t delay = 0;  // so far, in the voice's own clocks
    std::uint8_t samples = 0; // towards 3.84 ms
    std::uint8_t lasted = 0;  // units of that, for the length
    std::uint8_t waited = 0;  // the same for the envelope
  };

  void start(std::size_t index, std::uint8_t value);
  void write_voice(std::size_t index, unsigned which, std::uint8_t value);
  void set_pitch(Voice& voice, std::uint16_t mask, unsigned value);
  [[nodiscard]] bool silent() const;
  [[nodiscard]] unsigned input(std::size_t index) const;
  void advance(std::size_t index);
  void advance_time(Voice& voice);
  void advance_envelope(Voice& voice);
  void shift_noise();
  // ---- the fifth voice's pitch ----
  void begin_sweep();
  void advance_sweep();

  std::array<Voice, kVoices> voices_{};
  std::array<std::array<std::uint8_t, kSteps>, kWaves> waves_{};
  std::array<std::uint8_t, kSteps> modulation_{};
  std::uint8_t sweep_ = 0;
  std::uint8_t modulated_ = 0;     // values used; kSteps at the end
  std::uint16_t next_pitch_ = 0;   // for the end of this stretch
  std::uint16_t sweep_waited_ = 0; // samples
  std::uint16_t noise_ = 0;        // fifteen bits
};

} // namespace vitrine::devices
