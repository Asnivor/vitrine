// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <memory>

namespace vitrine::devices {

// The SID (MOS 6581, CSG 8580): libresidfp's emulation (residfp/, ported), behind the few calls a machine
// needs. It is clocked at the machine's clock, a cycle at a time in batches, and makes its own resampled
// output (two-pass sinc) at the host's rate; a read of OSC3 or ENV3 is exact once the machine has clocked
// it up to the read's cycle.
//
// Everything that changes as it runs is in its state; the chip and its analogue settings are fixed when it
// is made (the machine's sync settings: they change the sound, which is the emulation's output).
class Sid {
public:
  enum class Chip : std::uint8_t { Mos6581, Csg8580 };
  // How strongly the combined waveforms pull their bits down (libresidfp's three fits)
  enum class CombinedWaveforms : std::uint8_t { Average, Weak, Strong };
  // The 6581's filter capacitors: the C64's usual 470 pF, the first boards' 2200 pF, or 330 pF (as on the
  // boards Martin Galway's tunes were tuned to)
  enum class Caps6581 : std::uint8_t { Caps470, Caps2200, Caps330 };

  struct Config {
    Chip chip = Chip::Mos6581;
    double clock_hz = 1'022'727.0;
    int sample_rate = 48'000;
    // the 6581's filter, from dark to bright (its cutoff curve), and its range; the 8580's curve
    double filter_6581_curve = 0.5;
    double filter_6581_range = 0.5;
    double filter_8580_curve = 0.5;
    CombinedWaveforms combined = CombinedWaveforms::Average;
    Caps6581 caps = Caps6581::Caps470;
    bool filter = true;
  };

  explicit Sid(const Config& config);
  ~Sid();
  Sid(const Sid&) = delete;
  Sid& operator=(const Sid&) = delete;

  [[nodiscard]] const Config& config() const { return config_; }

  void reset();
  // the registers, $00-$1F (the C64 mirrors them every 32 bytes)
  [[nodiscard]] std::uint8_t read(int reg);
  [[nodiscard]] std::uint8_t peek(int reg) const;
  void write(int reg, std::uint8_t value);
  // the POTX and POTY lines (paddles, a 1351 mouse): 0-255
  void set_paddles(std::uint8_t x, std::uint8_t y);
  // EXT IN (a digi through the audio input: the SAM's, a cartridge's)
  void input(int value);

  // Runs `cycles` clock cycles, writing the samples made (mono, 16-bit) to `out`, which must hold
  // max_samples(cycles); returns how many.
  int clock(unsigned cycles, std::int16_t* out);
  [[nodiscard]] int max_samples(unsigned cycles) const;

  void sync_state(emu::StateArchive& ar);

private:
  struct Impl;
  Config config_;
  std::unique_ptr<Impl> impl_;
};

} // namespace vitrine::devices
