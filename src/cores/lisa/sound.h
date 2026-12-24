// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "emu/core.h"

#include <cstdint>

namespace vitrine::cores::lisa {

// The Lisa's speaker: a square wave from a VIA's shift register, at one of eight volumes. The 2/10 and the XL have a
// flip-flop after it, which halves its pitch and makes its two halves equal.
class Sound {
public:
  Sound(int clock, bool halved);

  void set_tone(bool high, std::uint64_t time);
  void set_volume(int volume, std::uint64_t time);
  emu::AudioView end_frame(std::uint64_t start, std::uint64_t end);
  void sync_state(emu::StateArchive& archive);

private:
  void set_level(std::uint64_t time);

  devices::StereoSynth synth_;
  bool halved_;
  bool tone_ = true;
  bool output_ = false;
  std::uint8_t volume_ = 0;
  int level_ = 0;
  std::uint64_t start_ = 0;  // of the frame under way
};

} // namespace vitrine::cores::lisa
