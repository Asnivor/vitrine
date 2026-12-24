// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <string>

namespace vitrine::cores::nc100 {

// The gate array's two tone channels: a square wave each, whose half period is a 15-bit number of 1.6276 us (614,400
// Hz, "nciospec"). The top bit of a channel's high byte turns it off.
class Tones {
public:
  // `clock_hz`: the clock that run_to()'s times are in.
  explicit Tones(int clock_hz) : clocks_per_unit_x2_(2 * clock_hz / kUnitHz) {}

  void set_volume(int volume);
  void reset();
  // Registers 0 to 3: channel A's low and high byte, then channel B's. Bring it up to date first.
  void write(int reg, std::uint8_t value, std::int64_t now);
  // Draws the waves up to `now`; the sound's frame began at `frame_start`.
  void run_to(devices::StereoSynth& synth, std::int64_t now, std::int64_t frame_start);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kUnitHz = 614'400;
  static constexpr int kOff = 0x8000;
  static constexpr int kShortest = 20; // 15 kHz: what is above that can't be heard from this loudspeaker

  struct Channel {
    std::uint16_t period = 0xFFFF;
    std::int64_t toggle_x2 = 0; // when the wave next changes, in halves of a clock
    devices::OneBitBeeper wave;
  };
  [[nodiscard]] static bool sounds(const Channel& channel) {
    return (channel.period & kOff) == 0 && channel.period >= kShortest;
  }

  const int clocks_per_unit_x2_;
  std::array<Channel, 2> channels_{Channel{0xFFFF, 0, devices::OneBitBeeper("a")},
                                   Channel{0xFFFF, 0, devices::OneBitBeeper("b")}};
};

} // namespace vitrine::cores::nc100
