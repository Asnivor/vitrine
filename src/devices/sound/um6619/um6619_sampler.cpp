// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Grgo Ružičanin and funacan contributors
// Derived from: Funacan @ 7517ca0727 src/sound/{apu.h,apu.cpp,apu_mixer.cpp}
// Modifications: Copyright (C) 2026 Vitrine contributors

// The registers:
//
//   11h, 12h  the timer's count, from which it goes up to 10000h, five clocks each
//   14h       the timer on; read, which half it is in, and its interrupt ends
//   16h       read: bit 6 while streams play, and their interrupt ends
//   17h       a voice's number, and in the upper four bits whether it starts or stops
//   20h, 30h  sixteen each: the pitch, where 0400h is a sample for a sample
//   40h       bit 1: the voice has an envelope
//   50h       bit 0: it plays once; bits 3 to 1: 40h samples to 2000h
//   60h, 70h  where it starts, in 40h samples; the upper byte first
//   90h       it is a stream, which asks for more at its end
//   A0h - D0h how fast it rises, falls, goes on falling; the level in between, and how fast it ends
//   E0h       how loud, left and right

#include "devices/sound/um6619/um6619_sampler.h"

#include <algorithm>
#include <limits>

namespace vitrine::devices {

namespace {

constexpr std::uint32_t kFull = std::numeric_limits<std::uint32_t>::max();
constexpr std::uint32_t kSlowest = 857; // of what falls evenly, a sample

enum : unsigned {
  kTimerLow = 0x11,
  kTimerHigh = 0x12,
  kTimer = 0x14,
  kStreams = 0x16,
  kKey = 0x17,
  kPitchLow = 0x20,
  kPitchHigh = 0x30,
  kControl = 0x40,
  kLength = 0x50,
  kStartHigh = 0x60,
  kStartLow = 0x70,
  kStream = 0x90,
  kAttack = 0xA0,
  kDecay = 0xB0,
  kSustain = 0xC0,
  kRelease = 0xD0,
  kVolume = 0xE0,
};

} // namespace

void Um6619Sampler::reset() {
  registers_.fill(0);
  voices_.fill({});
  clock_ = 0;
  sum_ = {};
  out_ = {};
  timer_runs_ = timer_half_ = timer_interrupt_ = stream_interrupt_ = false;
  timer_left_ = 0;
}

unsigned Um6619Sampler::start_of(std::size_t voice) const {
  return (own(kStartHigh, voice) << 8 | own(kStartLow, voice)) << 6 & 0xFFFF;
}
unsigned Um6619Sampler::length_of(std::size_t voice) const { return 0x40U << (own(kLength, voice) >> 1 & 7); }
int Um6619Sampler::timer_clocks() const {
  constexpr int kTimerStep = 5;
  return kTimerStep * (0x10000 - (registers_[kTimerHigh] << 8 | registers_[kTimerLow]));
}

bool Um6619Sampler::tick() {
  constexpr int kVoiceClocks = kSampleClocks / static_cast<int>(kVoices);
  if (timer_runs_ && --timer_left_ <= 0) {
    timer_left_ = timer_clocks();
    timer_half_ = !timer_half_;
    timer_interrupt_ = true;
  }
  if (clock_ % kVoiceClocks == 0) {
    run_voice(static_cast<std::size_t>(clock_ / kVoiceClocks));
  }
  if (++clock_ < kSampleClocks) {
    return false;
  }
  clock_ = 0;
  for (std::size_t side = 0; side < out_.size(); ++side) {
    out_[side] = std::clamp(sum_[side] >> 4, -0x8000, 0x7FFF);
  }
  sum_ = {};
  return true;
}

std::uint8_t Um6619Sampler::read(std::uint8_t index) {
  constexpr unsigned kFlag = 0x40;
  unsigned value = registers_[index];
  if (index == kTimer) {
    timer_interrupt_ = false;
    value = (value & ~kFlag) | (timer_half_ ? kFlag : 0U);
  } else if (index == kStreams) {
    stream_interrupt_ = false;
    bool busy = false;
    for (std::size_t voice = 0; voice < kVoices; ++voice) {
      busy = busy || (voices_[voice].playing && own(kStream, voice) != 0);
    }
    value = (value & ~kFlag) | (busy ? kFlag : 0U);
  }
  return static_cast<std::uint8_t>(value);
}

void Um6619Sampler::write(std::uint8_t index, std::uint8_t value) {
  registers_[index] = value;
  if (index == kTimer) {
    if ((value & 0xC0) == 0) {
      timer_runs_ = timer_interrupt_ = false;
    } else if (!timer_runs_) {
      timer_runs_ = true;
      timer_left_ = timer_clocks();
    }
  } else if (index == kKey) {
    key(value & 0x0F, (value & 0xF0) != 0);
  }
}

void Um6619Sampler::key(std::size_t voice, bool on) {
  Voice& it = voices_[voice];
  const bool envelope = (own(kControl, voice) & 2) != 0 && own(kStream, voice) == 0;
  if (!on) {
    it.phase = Phase::Release;
    it.playing = it.playing && envelope;
    return;
  }
  constexpr unsigned kAtOnce = 31;
  const bool at_once = (own(kAttack, voice) & 0x1F) == kAtOnce;
  if (!envelope || at_once) {
    it.level = kFull;
  } else if (!it.playing) {
    it.level = 0;
  }
  it.phase = at_once ? Phase::Decay : Phase::Attack;
  it.at = static_cast<std::uint16_t>(start_of(voice));
  it.end = static_cast<std::uint16_t>(it.at + length_of(voice));
  it.fraction = 0;
  it.playing = true;
}

void Um6619Sampler::run_voice(std::size_t voice) {
  Voice& it = voices_[voice];
  if (!it.playing) {
    return;
  }
  const bool stream = own(kStream, voice) != 0;
  const bool once = (own(kLength, voice) & 1) != 0;
  const int sample = memory_[it.at];
  if (sample == 0 && stream && once) { // a nought ends a stream
    it.playing = false;
    stream_interrupt_ = true;
    return;
  }

  const unsigned volume = own(kVolume, voice);
  std::array<unsigned, 2> gains = {volume & 0xF0, volume << 4 & 0xF0};
  const bool envelope = it.phase == Phase::Release || ((own(kControl, voice) & 2) != 0 && !stream);
  for (std::size_t side = 0; side < gains.size(); ++side) {
    const unsigned gain = envelope ? gains[side] * ((it.level >> 24) + 1) >> 8 : gains[side];
    sum_[side] += (sample - 0x80) * static_cast<int>(gain);
  }
  if (envelope) {
    run_envelope(voice);
  }

  const unsigned pitch = own(kPitchHigh, voice) << 8 | own(kPitchLow, voice);
  const unsigned moved = it.fraction + (pitch << 6);
  it.fraction = static_cast<std::uint16_t>(moved & 0xFFFF);
  it.at = static_cast<std::uint16_t>(it.at + (moved >> 16));
  if (it.at < it.end) {
    return;
  }
  if (stream) {
    stream_interrupt_ = true;
    it.at = static_cast<std::uint16_t>(start_of(voice));
    it.end = static_cast<std::uint16_t>(it.at + length_of(voice));
  } else if (once) {
    it.playing = false;
  } else {
    it.at = static_cast<std::uint16_t>(it.at - length_of(voice));
  }
}

void Um6619Sampler::run_envelope(std::size_t voice) {
  Voice& it = voices_[voice];
  const auto fall = [&it](std::uint32_t step) {
    if (it.level <= step) {
      it.level = 0;
      it.playing = false;
    } else {
      it.level -= step;
    }
  };
  // Rising and falling go a part of the way that is left, and the last of it at once.
  const auto part = [](std::uint32_t way, unsigned rate, unsigned slowest) { return way >> (slowest - rate / 2); };
  switch (it.phase) {
  case Phase::Attack: {
    constexpr std::uint32_t kNear = 0x01FFFFFF;
    const unsigned rate = own(kAttack, voice) & 0x1F;
    const std::uint32_t way = kFull - it.level;
    if (rate == 31 || (rate != 0 && way <= kNear)) {
      it.level = kFull;
      it.phase = Phase::Decay;
    } else if (rate != 0) {
      it.level += part(way, rate, 18);
    }
    break;
  }
  case Phase::Decay: {
    constexpr std::uint32_t kNear = 0x00FFFFFF;
    const unsigned rate = own(kDecay, voice) & 0x1F;
    const std::uint32_t target = kFull - (static_cast<std::uint32_t>(own(kRelease, voice) & 0xF0) << 24);
    const std::uint32_t way = it.level > target ? it.level - target : 0;
    if (rate != 0 && way <= kNear) {
      it.level = target;
      it.phase = Phase::Sustain;
    } else if (rate != 0) {
      it.level -= part(way, rate, 20);
    }
    break;
  }
  case Phase::Sustain:
    if (const unsigned rate = own(kSustain, voice) & 0x1F; rate != 0) {
      fall(kSlowest << (rate / 2));
    }
    break;
  case Phase::Release: {
    const unsigned rate = own(kRelease, voice) & 0x0F;
    fall(rate == 0 ? kFull : kSlowest << rate);
    break;
  }
  }
}

void Um6619Sampler::sync_state(emu::StateArchive& archive) {
  archive.section("um6619", 1, [&] {
    archive.sync_array("registers", std::span(registers_));
    for (Voice& voice : voices_) {
      archive.sync("playing", voice.playing);
      archive.sync("phase", voice.phase);
      archive.sync("at", voice.at);
      archive.sync("end", voice.end);
      archive.sync("fraction", voice.fraction);
      archive.sync("level", voice.level);
    }
    archive.sync("clock", clock_);
    archive.sync_array("sum", std::span(sum_));
    archive.sync_array("out", std::span(out_));
    archive.sync("timer_runs", timer_runs_);
    archive.sync("timer_half", timer_half_);
    archive.sync("timer_left", timer_left_);
    archive.sync("timer_interrupt", timer_interrupt_);
    archive.sync("stream_interrupt", stream_interrupt_);
  });
}

} // namespace vitrine::devices
