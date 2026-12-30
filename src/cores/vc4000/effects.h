// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::cores::vc4000 {

// The effects register at 1E80h and the parts behind it, as measured on Voltmace's Database: the PVI's tone, noise
// that rides on it, an explosion that dies away, and four volumes. Bit 5 isn't of the sound: it is the colours'.
//
//   7-6  volume   5  colours as written   4  explosion   3  noise   2  tone
class Effects {
public:
  static constexpr std::uint8_t kPlainColours = 0x20;
  static constexpr int kLoudest = 1'600; // of what line() returns
  static constexpr int kPart = 640;       // of it, the tone alone

  void reset() { *this = {}; }
  void write(std::uint8_t value) { value_ = value; }
  [[nodiscard]] std::uint8_t value() const { return value_; }

  // The level from here to the next line of the picture. `tone_off`: the PVI has none to give, and holds its output.
  int line(bool tone, bool tone_off) {
    constexpr std::uint32_t kTaps = 0x12000; // a register of 17 bits stands in for the transistor's noise
    noise_ = (noise_ >> 1) ^ ((noise_ & 1) != 0 ? kTaps : 0u);
    const bool crackle = (noise_ & 1) != 0;

    // A capacitor, full in 5 ms, that the explosion's bit charges and that is empty after some 1.6 s
    constexpr std::int32_t kFull = 1 << 20;
    constexpr std::int32_t kChargeLines = 16;
    constexpr std::int32_t kDecayLines = 6'250;
    if ((value_ & kExplosion) != 0) {
      charge_ += (kFull - charge_) / kChargeLines;
    } else {
      charge_ -= (charge_ + kDecayLines - 1) / kDecayLines;
    }

    const bool noise_on = (value_ & kNoise) != 0;
    int level = 0;
    if (tone) {
      level = (value_ & kTone) != 0 ? kPart : noise_on ? kPart / 2 : 0; // the noise lets half of it through
    }
    if (noise_on && crackle && (tone || tone_off)) {
      level += kPart / 2;
    }
    if (crackle) {
      level += static_cast<int>(static_cast<std::int64_t>(kPart) * charge_ / kFull);
    }
    constexpr std::array<int, 4> kPercent = {100, 65, 40, 25};
    return level * kPercent[value_ >> 6] / 100;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("effects", 1, [&] {
      archive.sync("value", value_);
      archive.sync("noise", noise_);
      archive.sync("charge", charge_);
    });
  }

private:
  static constexpr std::uint8_t kExplosion = 0x10;
  static constexpr std::uint8_t kNoise = 0x08;
  static constexpr std::uint8_t kTone = 0x04;

  std::uint8_t value_ = 0;
  std::uint32_t noise_ = 1;
  std::int32_t charge_ = 0;
};

} // namespace vitrine::cores::vc4000
