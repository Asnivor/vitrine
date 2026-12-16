// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"

#include <memory>

namespace vitrine::devices {

// YM2203 or YM2608, clocked at an integer multiple of the CPU frequency.
// The host advances the chip before register access and at each scanline.
class YmOpn {
public:
  explicit YmOpn(int multiplier = 1, std::span<const std::uint8_t> rhythm = {});
  ~YmOpn();
  void reset();
  void run_to(int cycle, StereoSynth& synth);
  void end_frame();
  void write(int port, std::uint8_t value);
  std::uint8_t read(int port);
  void inputs(std::uint8_t first, std::uint8_t second);
  bool interrupt() const;
  int next_event() const;
  void sync_state(emu::StateArchive& archive);

private:
  struct Engine;
  std::unique_ptr<Engine> engine_;
};

} // namespace vitrine::devices
