// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/sound/lmc1992.cpp (Microwire command layout)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/sound/lmc1992/lmc1992.h"

#include <algorithm>

namespace vitrine::devices {
namespace {
// Powers of 10 in 2 dB steps about the flat setting, in Q12.
constexpr int kTone[] = {1029, 1295, 1631, 2053, 2584, 3254, 4096, 5157, 6492, 8173, 10289, 12953, 16307};
constexpr int kFlat = 6;
constexpr unsigned kDevice = 2;
} // namespace

void Lmc1992::command(unsigned word) {
  if ((word >> 9) != kDevice) {
    return;
  }
  const int function = (word >> 6) & 7;
  int data = word & 63;
  if (function == kInput) {
    data &= 7;
  } else if (function == kBass || function == kTreble) {
    data = std::min(data & 15, 12);
  } else if (function == kVolume) {
    data = std::min(data, 40);
  } else {
    data = std::min(data & 31, 20);
  }
  controls_[function] = data;
  update_gain();
}

void Lmc1992::update_gain() {
  for (int channel = 0; channel < 2; ++channel) {
    const int steps = 60 - controls_[kVolume] - controls_[channel == 0 ? kFrontLeft : kFrontRight];
    // One attenuation step is 10^(-2/20). Retain eight guard bits.
    std::int64_t level = 1 << 24;
    for (int i = 0; i < steps; ++i) {
      level = level * 52057 / 65536;
    }
    gain_[channel] = static_cast<int>(level >> 8);
  }
}

std::int16_t Lmc1992::mix(int channel, int primary, int auxiliary) {
  const int input = primary + (controls_[kInput] == 1 ? auxiliary : 0);
  // Approximate shelving filters with two fixed-point one-pole sections.
  // Keep their history even when the controls are flat.
  bass_[channel] += (input * 256 - bass_[channel]) / 64;
  treble_[channel] += (input * 256 - treble_[channel]) / 2;
  const int low = bass_[channel] / 256;
  const int high = input - treble_[channel] / 256;
  const int sample = input + low * (kTone[controls_[kBass]] - kTone[kFlat]) / 4096 +
                     high * (kTone[controls_[kTreble]] - kTone[kFlat]) / 4096;
  const auto output = static_cast<std::int64_t>(sample) * gain_[channel] / 65536;
  return static_cast<std::int16_t>(std::clamp<std::int64_t>(output, -32768, 32767));
}

void Lmc1992::sync_state(emu::StateArchive& archive) {
  archive.section("LMC1992", 1, [&] {
    archive.sync_array("Controls", std::span(controls_));
    archive.sync_array("Bass", std::span(bass_));
    archive.sync_array("Treble", std::span(treble_));
    update_gain();
  });
}
} // namespace vitrine::devices
