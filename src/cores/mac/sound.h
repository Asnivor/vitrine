// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "emu/core.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::cores::mac {

// The Macintosh's sound: once a scan line the board loads a byte from the sound buffer into a counter, whose output
// is a pulse as long as the byte is large. The VIA's PB7 holds it low, which programs use for square waves, and three
// more lines set the volume. Behind it are the board's filters (docs/mac.md, "Sound").
//
// Times are counts of the CPU's clock since the machine started.
class Sound {
public:
  explicit Sound(int clock);
  void reset();

  // The byte for the scan line that starts at `time`.
  void load(std::uint8_t value, std::uint64_t time);
  // PB7 low lets the counter run.
  void set_enabled(bool on, std::uint64_t time);
  void set_volume(int volume, std::uint64_t time);

  emu::AudioView end_frame(std::uint64_t start, std::uint64_t end);
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint64_t kNever = ~std::uint64_t{0};

  void run(std::uint64_t time);
  void set_level(std::uint64_t time);
  std::int16_t filter(std::int16_t sample);

  devices::StereoSynth synth_;
  std::vector<std::int16_t> samples_;
  std::uint64_t start_ = 0;         // of the frame under way
  std::uint64_t rise_ = kNever;     // when the counter runs out and the output rises
  bool high_ = false;
  bool enabled_ = false;
  std::uint8_t volume_ = 3;
  int level_ = 0;
  std::array<std::int64_t, 6> history_{};  // the filters' last inputs and outputs
};

} // namespace vitrine::cores::mac
