// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <string>

namespace vitrine::devices {

// An 8-bit DAC on a printer port (README.md): a byte written is a level, unsigned with &80 the middle, into a
// machine's stereo synth at the cycle it is written. Two channels, for the stereo DACs; a mono one sets both.
class Dac8 {
public:
  explicit Dac8(std::string id) : id_(std::move(id)) {}

  // 0-100. Full scale, as the beeper's, is a third of the 16-bit range, leaving room for the other sources.
  void set_volume(int volume) { full_ = volume * ((32767 / 3) / 100); }

  void set_left(StereoSynth& out, std::uint32_t time, std::uint8_t value) { set(out, time, value, left_, emitted_l_, true); }
  void set_right(StereoSynth& out, std::uint32_t time, std::uint8_t value) {
    set(out, time, value, right_, emitted_r_, false);
  }
  void set_both(StereoSynth& out, std::uint32_t time, std::uint8_t value) {
    set_left(out, time, value);
    set_right(out, time, value);
  }
  [[nodiscard]] std::uint8_t left() const { return left_; }
  [[nodiscard]] std::uint8_t right() const { return right_; }

  void sync_state(emu::StateArchive& ar) {
    ar.section("Dac_" + id_, 1, [&] {
      ar.sync("left", left_);
      ar.sync("right", right_);
      ar.sync("emitted_l", emitted_l_);
      ar.sync("emitted_r", emitted_r_);
    });
  }

private:
  // The level's step into the synth: from what was last put in (so a volume change mid-sound is a step, not a drift).
  void set(StereoSynth& out, std::uint32_t time, std::uint8_t value, std::uint8_t& held, std::int32_t& emitted, bool left) {
    held = value;
    const std::int32_t level = (static_cast<int>(value) - 0x80) * full_ / 0x80;
    const std::int32_t delta = level - emitted;
    if (delta != 0) {
      emitted = level;
      out.add_delta(time, left ? delta : 0, left ? 0 : delta);
    }
  }

  std::string id_;
  int full_ = 0;
  std::uint8_t left_ = 0x80, right_ = 0x80;
  std::int32_t emitted_l_ = 0, emitted_r_ = 0;
};

} // namespace vitrine::devices
