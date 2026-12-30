// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Emulation.Cores/Sound/OneBitBeeper.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <string>

namespace vitrine::devices {

// A one-bit speaker (the Spectrum's beeper, the tape's EAR signal): sound is the line toggling.
// Each change adds a step of +/- the volume, centred, to the machine's StereoSynth at the T-state it
// happened.
class OneBitBeeper {
public:
  explicit OneBitBeeper(std::string id) : id_(std::move(id)) {}

  // 0-100. As BizHawk: full scale is a third of the 16-bit range, leaving room for the other sources.
  void set_volume(int volume) { amplitude_ = volume * ((32767 / 3) / 100); }
  [[nodiscard]] int volume() const { return amplitude_ / ((32767 / 3) / 100); }

  // The line's level at `time` (input clocks into the frame).
  void set_level(StereoSynth& out, std::uint32_t time, bool level) {
    if (level == level_) {
      return;
    }
    level_ = level;
    const int delta = level ? amplitude_ : -amplitude_;
    out.add_delta(time, delta, delta);
  }
  [[nodiscard]] bool level() const { return level_; }

  void sync_state(emu::StateArchive& ar) {
    ar.section("Beeper_" + id_, 1, [&] { ar.sync("level", level_); });
  }

private:
  std::string id_;
  int amplitude_ = 0;
  bool level_ = false;
};

} // namespace vitrine::devices
