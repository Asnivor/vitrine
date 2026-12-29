// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/vboy_vsu/vboy_vsu.h"

#include <algorithm>
#include <span>
#include <string>

namespace vitrine::devices {
namespace {

constexpr unsigned kPitches = 0x800;
constexpr unsigned kLoudest = 15;
constexpr unsigned kWaveClocks = 120;    // of 5 MHz in a sample
constexpr unsigned kNoiseClocks = 12;    // of 500 kHz
constexpr unsigned kLengthSamples = 160; // 3.84 ms
constexpr unsigned kEnvelopeUnits = 4;   // of that
constexpr unsigned kSweepSamples = 40;   // 0.96 ms

constexpr std::uint32_t kModulationStart = 0x280;
constexpr std::uint32_t kModulationEnd = 0x300;
constexpr std::uint32_t kRegisters = 0x400;
constexpr std::uint32_t kStopAll = 0x580;

// A voice's second envelope register.
constexpr unsigned kChanges = 0x01;
constexpr unsigned kRepeats = 0x02;
constexpr unsigned kModulates = 0x10; // rather than sweeps
constexpr unsigned kModulationRepeats = 0x20;
constexpr unsigned kPitchChanges = 0x40;
constexpr unsigned kTapShift = 4;
// The first.
constexpr unsigned kGrows = 0x08;
// The sweep register.
constexpr unsigned kSweepsUp = 0x08;
constexpr unsigned kSlowSweep = 0x80;

constexpr std::array<unsigned, 8> kTaps = {14, 10, 13, 4, 8, 6, 9, 11};
constexpr unsigned kNoiseBits = 0x7FFF;

} // namespace

void VboyVsu::reset() { *this = VboyVsu{}; }

bool VboyVsu::silent() const {
  return std::none_of(voices_.begin(), voices_.end(), [](const Voice& voice) { return voice.on; });
}

void VboyVsu::write(std::uint32_t address, std::uint8_t value) {
  address &= 0x7FC;
  const std::size_t step = address >> 2 & (kSteps - 1);
  if (address < kModulationStart) {
    if (silent()) { // the chip reads its waves otherwise
      waves_[address >> 7][step] = value & 0x3F;
    }
  } else if (address < kModulationEnd) {
    if (!voices_[kSweeping].on) {
      modulation_[step] = value;
    }
  } else if (address == kStopAll) {
    if ((value & 1) != 0) {
      for (Voice& voice : voices_) {
        voice.on = false;
      }
    }
  } else if (address >= kRegisters && (address >> 6 & 15) < kVoices) {
    write_voice(address >> 6 & 15, address >> 2 & 15, value);
  }
}

void VboyVsu::write_voice(std::size_t index, unsigned which, std::uint8_t value) {
  Voice& voice = voices_[index];
  switch (which) {
  case 0:
    start(index, value);
    break;
  case 1:
    voice.left = value >> 4;
    voice.right = value & 15;
    break;
  case 2:
    set_pitch(voice, 0x0FF, value);
    break;
  case 3:
    set_pitch(voice, 0x700, static_cast<unsigned>(value) << 8);
    break;
  case 4:
    voice.envelope = value;
    voice.start_volume = voice.volume = value >> 4;
    break;
  case 5:
    voice.control = value;
    if (index == kNoise) {
      noise_ = 0;
    }
    break;
  case 6:
    voice.wave = value & 7;
    break;
  case 7:
    if (index == kSweeping) {
      sweep_ = value;
    }
    break;
  default:
    break;
  }
}

void VboyVsu::set_pitch(Voice& voice, std::uint16_t mask, unsigned value) {
  voice.written = static_cast<std::uint16_t>((voice.written & ~mask) | (value & mask));
  voice.pitch = static_cast<std::uint16_t>((voice.pitch & ~mask) | (value & mask));
}

void VboyVsu::start(std::size_t index, std::uint8_t value) {
  Voice& voice = voices_[index];
  voice.on = (value & 0x80) != 0;
  voice.stops = (value & 0x20) != 0;
  voice.length = value & 0x1F;
  voice.step = 0;
  voice.delay = 0;
  voice.samples = voice.lasted = voice.waited = 0;
  if (index == kNoise) {
    noise_ = 0;
  }
  if (index == kSweeping) {
    modulated_ = 0;
    begin_sweep();
  }
}

// ---- the fifth voice's pitch: what the next stretch has is worked out as this one begins ----
void VboyVsu::begin_sweep() {
  Voice& voice = voices_[kSweeping];
  sweep_waited_ = 0;
  if ((voice.control & kModulates) != 0) {
    const std::uint8_t change = modulation_[std::min<std::size_t>(modulated_, kSteps - 1)];
    const unsigned sum = voice.written + change - ((change & 0x80) != 0 ? 0x100U : 0U);
    next_pitch_ = static_cast<std::uint16_t>(sum & (kPitches - 1));
    return;
  }
  const unsigned change = static_cast<unsigned>(voice.pitch) >> (sweep_ & 7);
  const unsigned next = (sweep_ & kSweepsUp) != 0 ? voice.pitch + change : voice.pitch - change;
  if (next >= kPitches) {
    voice.on = false; // whether or not the pitch is to change at all
  }
  next_pitch_ = static_cast<std::uint16_t>(next & (kPitches - 1));
}

void VboyVsu::advance_sweep() {
  Voice& voice = voices_[kSweeping];
  const unsigned interval = sweep_ >> 4 & 7;
  if (interval == 0) {
    return;
  }
  const unsigned unit = (sweep_ & kSlowSweep) != 0 ? kSweepSamples * 8 : kSweepSamples;
  if (++sweep_waited_ < interval * unit) {
    return;
  }
  const bool modulates = (voice.control & kModulates) != 0;
  const bool finished = modulates && modulated_ >= kSteps;
  if ((voice.control & kPitchChanges) != 0 && !finished) {
    voice.pitch = next_pitch_;
    if (modulates && ++modulated_ == kSteps && (voice.control & kModulationRepeats) != 0) {
      modulated_ = 0;
    }
  }
  begin_sweep();
}

// ---- time ----
void VboyVsu::advance_envelope(Voice& voice) {
  if ((voice.control & kChanges) == 0) {
    return;
  }
  const bool grows = (voice.envelope & kGrows) != 0;
  if (voice.volume != (grows ? kLoudest : 0)) {
    voice.volume = static_cast<std::uint8_t>(grows ? voice.volume + 1 : voice.volume - 1);
  } else if ((voice.control & kRepeats) != 0) {
    voice.volume = voice.start_volume;
  }
}

void VboyVsu::advance_time(Voice& voice) {
  if (++voice.samples < kLengthSamples) {
    return;
  }
  voice.samples = 0;
  if (++voice.waited >= ((voice.envelope & 7U) + 1) * kEnvelopeUnits) {
    voice.waited = 0;
    advance_envelope(voice);
  }
  voice.lasted = static_cast<std::uint8_t>((voice.lasted + 1) & 0x3F);
  if (voice.stops && voice.lasted > voice.length) {
    voice.on = false;
  }
}

void VboyVsu::shift_noise() {
  const unsigned tap = kTaps[voices_[kNoise].control >> kTapShift & 7];
  const unsigned bit = ((noise_ >> 7 ^ noise_ >> tap) & 1) ^ 1;
  noise_ = static_cast<std::uint16_t>((noise_ << 1U | bit) & kNoiseBits);
}

void VboyVsu::advance(std::size_t index) {
  Voice& voice = voices_[index];
  const unsigned period = kPitches - voice.pitch;
  unsigned delay = voice.delay + (index == kNoise ? kNoiseClocks : kWaveClocks);
  for (; delay >= period; delay -= period) {
    if (index == kNoise) {
      shift_noise();
    } else {
      voice.step = static_cast<std::uint8_t>((voice.step + 1U) % kSteps);
    }
  }
  voice.delay = static_cast<std::uint16_t>(delay);
  if (index == kSweeping) {
    advance_sweep();
  }
  advance_time(voice);
}

unsigned VboyVsu::input(std::size_t index) const {
  constexpr unsigned kFull = 63;
  const Voice& voice = voices_[index];
  if (index == kNoise) {
    return (noise_ & 1) != 0 ? kFull : 0;
  }
  return voice.wave < kWaves ? waves_[voice.wave][voice.step] : 0;
}

VboyVsu::Level VboyVsu::sample() {
  unsigned left = 0;
  unsigned right = 0;
  for (std::size_t index = 0; index < kVoices; ++index) {
    const Voice& voice = voices_[index];
    if (!voice.on) {
      continue;
    }
    const auto amplitude = [&](unsigned side) {
      const unsigned product = side * voice.volume;
      return product == 0 ? 0 : (product >> 3) + 1;
    };
    const unsigned value = input(index);
    left += value * amplitude(voice.left);
    right += value * amplitude(voice.right);
    advance(index);
  }
  constexpr unsigned kLost = 4; // bits, on the way to the converter
  return {static_cast<int>(left >> kLost), static_cast<int>(right >> kLost)};
}

void VboyVsu::sync_state(emu::StateArchive& archive) {
  archive.section("vboy_vsu", 1, [&] {
    for (std::size_t index = 0; index < kVoices; ++index) {
      Voice& voice = voices_[index];
      const std::string name = "voice" + std::to_string(index);
      archive.sync(name + "_on", voice.on);
      archive.sync(name + "_stops", voice.stops);
      archive.sync(name + "_length", voice.length);
      archive.sync(name + "_left", voice.left);
      archive.sync(name + "_right", voice.right);
      archive.sync(name + "_written", voice.written);
      archive.sync(name + "_pitch", voice.pitch);
      archive.sync(name + "_start_volume", voice.start_volume);
      archive.sync(name + "_volume", voice.volume);
      archive.sync(name + "_envelope", voice.envelope);
      archive.sync(name + "_control", voice.control);
      archive.sync(name + "_wave", voice.wave);
      archive.sync(name + "_step", voice.step);
      archive.sync(name + "_delay", voice.delay);
      archive.sync(name + "_samples", voice.samples);
      archive.sync(name + "_lasted", voice.lasted);
      archive.sync(name + "_waited", voice.waited);
      voice.written &= kPitches - 1;
      voice.pitch &= kPitches - 1;
      voice.step %= kSteps;
    }
    for (std::size_t index = 0; index < kWaves; ++index) {
      archive.sync_array("wave" + std::to_string(index), std::span(waves_[index]));
    }
    archive.sync_array("modulation", std::span(modulation_));
    archive.sync("sweep", sweep_);
    archive.sync("modulated", modulated_);
    archive.sync("next_pitch", next_pitch_);
    archive.sync("sweep_waited", sweep_waited_);
    archive.sync("noise", noise_);
  });
}

} // namespace vitrine::devices
