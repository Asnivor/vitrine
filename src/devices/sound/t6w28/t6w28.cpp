// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/component/audio/t6w28/
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/sound/t6w28/t6w28.h"

namespace vitrine::devices {
namespace {

constexpr std::uint16_t kSeed = 0x4000;

// Each step is two decibels.
constexpr std::array<int, 16> kLevels = {
    T6w28::kLoudest, 4766, 3786, 3007, 2389, 1897, 1507, 1197, 951, 755, 600, 477, 379, 301, 239, 0};

} // namespace

void T6w28::power_on() {
  voices_ = {};
  latch_ = 0;
  noise_ = 0;
  shifter_ = kSeed;
  halved_ = false;
}

void T6w28::put_period(Voice& voice, std::uint8_t value) {
  const unsigned period =
      (value & 0x80) != 0 ? (voice.period & 0x3F0U) | (value & 0x0FU) : (voice.period & 0x00FU) | (value & 0x3FU) << 4;
  voice.period = static_cast<std::uint16_t>(period);
}

void T6w28::write_left(std::uint8_t value) {
  if ((value & 0x80) != 0) {
    latch_ = value;
  }
  Voice& voice = voices_[latch_ >> 5 & 3];
  if ((latch_ & 0x10) == 0) {
    if ((latch_ >> 5 & 3) != kNoise) {
      put_period(voice, value);
    }
  } else if ((value & 0x80) != 0) {
    voice.left = value & 0x0F;
  }
}

void T6w28::write_right(std::uint8_t value) {
  if ((value & 0x80) != 0) {
    latch_ = value;
  }
  const unsigned which = latch_ >> 5 & 3;
  if ((latch_ & 0x10) == 0) {
    if (which == kNoise - 1) { // here the third tone's place holds the noise's
      put_period(voices_[kNoise], value);
    } else if (which == kNoise && (value & 0x80) != 0) {
      noise_ = value & 0x07;
      shifter_ = kSeed;
    }
  } else if ((value & 0x80) != 0) {
    voices_[which].right = value & 0x0F;
  }
}

void T6w28::tick() {
  for (std::size_t index = 0; index < kVoices; ++index) {
    Voice& voice = voices_[index];
    if (voice.counter > 1) {
      --voice.counter;
      continue;
    }
    if (index != kNoise) {
      voice.counter = voice.period;
      voice.high = !voice.high;
      continue;
    }
    const unsigned rate = noise_ & 3;
    voice.counter = rate == 3 ? voice.period : static_cast<std::uint16_t>(0x10U << rate);
    halved_ = !halved_;
    if (halved_) {
      const unsigned fed = (noise_ & 4) != 0 ? (shifter_ ^ shifter_ >> 1) & 1U : shifter_ & 1U;
      voice.high = (shifter_ & 1) == 0;
      shifter_ = static_cast<std::uint16_t>(shifter_ >> 1 | fed << 14);
    }
  }
}

T6w28::Level T6w28::level() const {
  Level sum;
  for (const Voice& voice : voices_) {
    if (voice.high) {
      sum.left += kLevels[voice.left & 15];
      sum.right += kLevels[voice.right & 15];
    }
  }
  return sum;
}

void T6w28::sync_state(emu::StateArchive& archive) {
  for (Voice& voice : voices_) {
    archive.sync("period", voice.period);
    archive.sync("counter", voice.counter);
    archive.sync("left", voice.left);
    archive.sync("right", voice.right);
    archive.sync("high", voice.high);
  }
  archive.sync("latch", latch_);
  archive.sync("noise", noise_);
  archive.sync("shifter", shifter_);
  archive.sync("halved", halved_);
}

} // namespace vitrine::devices
