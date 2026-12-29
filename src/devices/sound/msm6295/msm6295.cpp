// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/msm6295/msm6295.h"

#include <algorithm>
#include <cstddef>
#include <string>

namespace vitrine::devices {
namespace {

constexpr std::array<int, 49> kSteps = {16,  17,  19,  21,  23,  25,   28,   31,   34,   37,  41,  45,  50,
                                        55,  60,  66,  73,  80,  88,   97,   107,  118,  130, 143, 157, 173,
                                        190, 209, 230, 253, 279, 307,  337,  371,  408,  449, 494, 544, 598,
                                        658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552};
constexpr std::array<int, 8> kStepChanges = {-1, -1, -1, -1, 2, 4, 6, 8};
// 0 to 24 decibels down, 3.2 at first and then about 3 a step, in 32nds. The data sheet has no more than these nine.
constexpr std::array<int, 9> kLoudness = {32, 22, 16, 11, 8, 6, 4, 3, 2};
constexpr std::uint32_t kAddressMask = 0x3FFFF;

} // namespace

std::uint8_t Msm6295::read(std::uint32_t address) const {
  address &= kAddressMask;
  return address < samples_.size() ? samples_[address] : std::uint8_t{0};
}

void Msm6295::reset() {
  voices_.fill({});
  phrase_ = -1;
}

void Msm6295::start(Voice& voice, int attenuation) const {
  // Eight bytes a phrase: where it starts and where it ends, in three bytes each.
  const auto phrase = static_cast<std::uint32_t>(phrase_) * 8;
  const auto address = [&](std::uint32_t at) {
    return (static_cast<std::uint32_t>(read(at)) << 16 | static_cast<std::uint32_t>(read(at + 1)) << 8 | read(at + 2)) &
           kAddressMask;
  };
  const std::uint32_t first = address(phrase);
  const std::uint32_t last = address(phrase + 3);
  if (first >= last) {
    return;
  }
  voice = {.at = first * 2,
           .end = last * 2 + 1,
           .loudness = static_cast<std::size_t>(attenuation) < kLoudness.size()
                           ? kLoudness[static_cast<std::size_t>(attenuation)]
                           : 0,
           .plays = true};
}

void Msm6295::write(std::uint8_t value) {
  if (phrase_ >= 0) {
    for (std::size_t voice = 0; voice < voices_.size(); ++voice) {
      // One that plays has to be stopped first.
      if ((value >> (4 + voice) & 1) != 0 && !voices_[voice].plays) {
        start(voices_[voice], value & 0x0F);
      }
    }
    phrase_ = -1;
  } else if ((value & 0x80) != 0) {
    phrase_ = value & 0x7F;
  } else {
    for (std::size_t voice = 0; voice < voices_.size(); ++voice) {
      if ((value >> (3 + voice) & 1) != 0) {
        voices_[voice].plays = false;
      }
    }
  }
}

std::uint8_t Msm6295::status() const {
  unsigned status = 0xF0;
  for (std::size_t voice = 0; voice < voices_.size(); ++voice) {
    status |= voices_[voice].plays ? 1U << voice : 0U;
  }
  return static_cast<std::uint8_t>(status);
}

int Msm6295::sample() {
  int sum = 0;
  for (Voice& voice : voices_) {
    if (!voice.plays) {
      continue;
    }
    const unsigned value = read(voice.at >> 1) >> ((voice.at & 1) != 0 ? 0 : 4) & 0x0FU;
    const int step = kSteps[static_cast<std::size_t>(voice.step)];
    int change = step / 8;
    change += (value & 4) != 0 ? step : 0;
    change += (value & 2) != 0 ? step / 2 : 0;
    change += (value & 1) != 0 ? step / 4 : 0;
    voice.signal = std::clamp(voice.signal + ((value & 8) != 0 ? -change : change), -2048, 2047);
    voice.step = std::clamp(voice.step + kStepChanges[value & 7], 0, static_cast<int>(kSteps.size()) - 1);
    sum += voice.signal * voice.loudness / 32;
    if (voice.at++ == voice.end) {
      voice.plays = false;
    }
  }
  return sum;
}

void Msm6295::sync_state(emu::StateArchive& archive) {
  archive.section("Msm6295", 1, [&] {
    for (std::size_t index = 0; index < voices_.size(); ++index) {
      Voice& voice = voices_[index];
      archive.section("voice" + std::to_string(index), 1, [&] {
        archive.sync("at", voice.at);
        archive.sync("end", voice.end);
        archive.sync("signal", voice.signal);
        archive.sync("step", voice.step);
        archive.sync("loudness", voice.loudness);
        archive.sync("plays", voice.plays);
      });
    }
    archive.sync("phrase", phrase_);
    archive.sync("fast", fast_);
  });
}

} // namespace vitrine::devices
