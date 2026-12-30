// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023 Paul Scott Robson and the other authors of the Neo6502 firmware (MIT)
//
// Derived from: neo6502-firmware @ a0bc7c9592
//               core/firmware/common/sources/interface/{sndmanager,sndcreator,sfxmanager}.cpp

#include "cores/neo6502/sound.h"

#include "cores/neo6502/data_tables.h"

#include <algorithm>
#include <cstddef>

namespace vitrine::neo6502 {

namespace {

// What the firmware takes its rate to be. The hardware's is 30762 Hz, so its notes are 2.7% flat.
constexpr int kNominalRate = 31623;
constexpr std::uint8_t kNoise = 1;
constexpr int kUsualVolume = 100;

} // namespace

void Sound::reset() {
  channels_ = {};
  active_ = 0;
}

void Sound::sync_state(emu::StateArchive& s) {
  s.sync("active", active_);
  for (Channel& channel : channels_) {
    for (Note& note : channel.queue) {
      s.sync("frequency", note.frequency);
      s.sync("time", note.time);
      s.sync("slide", note.slide);
      s.sync("noise", note.noise);
      s.sync("volume", note.volume);
    }
    s.sync("queued", channel.queued);
    s.sync("playing", channel.playing);
    s.sync("frequency", channel.frequency);
    s.sync("slide", channel.slide);
    s.sync("type", channel.type);
    s.sync("volume", channel.volume);
    s.sync("ticks_left", channel.ticks_left);
    s.sync("limit", channel.limit);
    s.sync("count", channel.count);
    s.sync("high", channel.high);
    s.sync("wave_type", channel.wave_type);
    s.sync("wave_volume", channel.wave_volume);
    s.sync("noise_at", channel.noise_at);
  }
}

void Sound::update(Channel& channel) {
  if (channel.playing && channel.frequency != 0) {
    channel.limit = kNominalRate / channel.frequency / 2;
    channel.count = 0;
    channel.wave_type = channel.type;
    channel.wave_volume = channel.volume;
    channel.noise_at = 0;
  } else {
    channel.wave_volume = 0;
  }
}

std::uint8_t Sound::reset_channel(int channel) {
  if (channel >= kChannels) {
    return 1;
  }
  Channel& which = channels_[static_cast<std::size_t>(channel)];
  which.playing = false;
  which.ticks_left = 0;
  which.queued = 0;
  update(which);
  return 0;
}

void Sound::start_beep() {
  play(0, 220, 50, 0, 0, kUsualVolume);
  play(0, 440, 25, 0, 0, kUsualVolume);
}

int Sound::notes(int channel) const {
  if (channel > kChannels) {
    return -1;
  }
  if (channel == kChannels) {
    return 0; // the firmware looks past the last channel here
  }
  const Channel& which = channels_[static_cast<std::size_t>(channel)];
  return which.queued + (which.playing ? 1 : 0);
}

void Sound::next_note(Channel& channel) {
  if (channel.queued == 0 || channel.playing) {
    return;
  }
  const Note& note = channel.queue.front();
  channel.frequency = note.frequency;
  channel.slide = note.slide;
  channel.type = note.noise;
  channel.volume = note.volume;
  channel.playing = true;
  channel.ticks_left = note.time / 2;
  update(channel);
  std::shift_left(channel.queue.begin(), channel.queue.begin() + channel.queued, 1);
  --channel.queued;
}

std::uint8_t Sound::play(int channel, int frequency, int time, int slide, int type, int volume) {
  if (channel >= kChannels) {
    return 1;
  }
  Channel& which = channels_[static_cast<std::size_t>(channel)];
  if (which.queued != kQueue) {
    const bool down = (slide & 0x8000) != 0;
    int half = down ? slide / 2 - 0x8000 : slide / 2;
    if (slide != 0 && half == 0) {
      half = down ? -1 : 1;
    }
    which.queue[static_cast<std::size_t>(which.queued++)] = {
        static_cast<std::uint16_t>(frequency), static_cast<std::uint16_t>(time), static_cast<std::int16_t>(half),
        static_cast<std::uint8_t>(type), static_cast<std::uint8_t>(volume)};
  }
  next_note(which);
  return 0;
}

// An effect is a list of frequencies and times, two of the frequencies being noises.
std::uint8_t Sound::play_effect(int channel, int effect) {
  constexpr std::uint16_t kEnd = 0xFFFF;
  constexpr std::uint16_t kHiss = 0xFFFE;
  constexpr std::uint16_t kRisingNoise = 0xFFFD;
  if (channel >= kChannels) {
    return 1;
  }
  if (effect >= static_cast<int>(kEffectStarts.size())) {
    return 2;
  }
  for (std::size_t at = kEffectStarts[static_cast<std::size_t>(effect)]; kEffects[at] != kEnd; at += 2) {
    const int time = kEffects[at + 1];
    switch (kEffects[at]) {
    case kHiss:
      play(channel, 2000, time, 0, kNoise, kUsualVolume);
      break;
    case kRisingNoise:
      play(channel, 200, time, 40, kNoise, kUsualVolume);
      break;
    default:
      play(channel, kEffects[at], time, 0, 0, kUsualVolume);
    }
  }
  return 0;
}

void Sound::tick() {
  constexpr int kHighest = 4000;
  for (Channel& channel : channels_) {
    if (!channel.playing) {
      continue;
    }
    if (channel.ticks_left == 0) {
      channel.playing = false;
      if (channel.queued == 0) {
        update(channel);
      } else {
        next_note(channel);
      }
      continue;
    }
    --channel.ticks_left;
    if (channel.slide != 0) {
      // It goes round between 100 and 1200 Hz.
      channel.frequency += channel.slide;
      if (channel.frequency < 100) {
        channel.frequency += 1100;
      }
      if (channel.frequency > 1200) {
        channel.frequency -= 1100;
      }
      if (channel.frequency > kHighest) {
        channel.frequency = 0;
      }
      update(channel);
    }
  }
}

// The firmware adds a channel's level only to the sample where its wave turns over, so a square wave is a row of thin
// pulses, up and down in turn.
int Sound::next_sample() {
  int level = 0;
  const int active = active_;
  active_ = 0;
  for (Channel& channel : channels_) {
    if (channel.wave_volume == 0) {
      continue;
    }
    ++active_;
    if (channel.count-- != 0) {
      continue;
    }
    channel.count = channel.limit;
    channel.high = !channel.high;
    if (channel.wave_type == kNoise) {
      level += (kNoisePattern[static_cast<std::size_t>(channel.noise_at)] - 0x80) * channel.wave_volume / 128;
      channel.noise_at = (channel.noise_at + 1) % static_cast<std::int32_t>(kNoisePattern.size());
    } else {
      level += channel.high ? channel.wave_volume : -channel.wave_volume;
    }
  }
  if (active > 1) {
    level = level * 3 / 4;
  }
  return std::clamp(level, -127, 127);
}

} // namespace vitrine::neo6502
