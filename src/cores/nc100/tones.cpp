// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/nc100/tones.h"

#include <algorithm>
#include <cstddef>

namespace vitrine::cores::nc100 {

void Tones::set_volume(int volume) {
  for (Channel& channel : channels_) {
    channel.wave.set_volume(volume);
  }
}

void Tones::reset() {
  for (Channel& channel : channels_) {
    channel.period = 0xFFFF;
  }
}

void Tones::write(int reg, std::uint8_t value, std::int64_t now) {
  Channel& channel = channels_[static_cast<std::size_t>((reg >> 1) & 1)];
  const bool sounded = sounds(channel);
  const int period = (reg & 1) != 0 ? (channel.period & 0x00FF) | (value << 8) : (channel.period & 0xFF00) | value;
  channel.period = static_cast<std::uint16_t>(period);
  if (!sounded && sounds(channel)) {
    channel.toggle_x2 = 2 * now + static_cast<std::int64_t>(channel.period) * clocks_per_unit_x2_;
  }
}

void Tones::run_to(devices::StereoSynth& synth, std::int64_t now, std::int64_t frame_start) {
  for (Channel& channel : channels_) {
    if (!sounds(channel)) {
      continue;
    }
    while (channel.toggle_x2 < 2 * now) {
      const std::int64_t time = std::max<std::int64_t>(channel.toggle_x2 / 2 - frame_start, 0);
      channel.wave.set_level(synth, static_cast<std::uint32_t>(time), !channel.wave.level());
      channel.toggle_x2 += static_cast<std::int64_t>(channel.period) * clocks_per_unit_x2_;
    }
  }
}

void Tones::sync_state(emu::StateArchive& archive) {
  archive.section("tones", 1, [&] {
    for (Channel& channel : channels_) {
      archive.sync("period", channel.period);
      archive.sync("toggle", channel.toggle_x2);
      channel.wave.sync_state(archive);
    }
  });
}

} // namespace vitrine::cores::nc100
