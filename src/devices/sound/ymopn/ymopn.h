// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"

#include <functional>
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
  // The SSG's port A and B pins (registers 14 and 15) as callbacks, where the machine needs to see the writes or
  // supply the reads at the moment of the access (the MZ-2500's floppy reverse and palette bits). Without them,
  // `inputs` holds the two values read.
  void set_external_io(std::function<std::uint8_t(int)> read, std::function<void(int, std::uint8_t)> write);
  bool interrupt() const;
  int next_event() const;
  void sync_state(emu::StateArchive& archive);

private:
  struct Engine;
  std::unique_ptr<Engine> engine_;
};

} // namespace vitrine::devices
