// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/handhelds/handheld.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <cstdint>

namespace vitrine::cores::pic165x {

// A capacitor that a pin fills at once and that then runs down through a resistor, with a loudspeaker's transistor
// after it. How fast it falls, and how long it stays full to the ear, are MAME's measurements by ear.
struct Fade {
  std::int64_t filled; // in kOne: more than one is a while at full volume
  std::int64_t kept;   // of what is there, each millisecond, in kOne
};

class Volume {
public:
  static constexpr std::int64_t kOne = 1 << 16;

  void fill(std::int64_t to) { level_ = to; }
  void millisecond(std::int64_t kept) { level_ = level_ * kept / kOne; }
  [[nodiscard]] int apply(int speaker) const { return static_cast<int>(speaker * std::min(level_, kOne) / kOne); }
  void clear() { level_ = 0; }

  void sync_state(emu::StateArchive& archive) { archive.sync("volume", level_); }

private:
  std::int64_t level_ = 0;
};

// The Sound FX Phasor's: C2 (4.7 uF) rises with pin B0 and runs down through R11, and each time B3 rises C5 (0.1 uF)
// hands it a little more. Its voltage goes through a transistor to a divider, whose lower half is the resistors that
// B5 to B7 connect, and through two more to the loudspeaker.
class Synthesiser {
public:
  void pins(std::uint8_t b) {
    const auto rose = static_cast<std::uint8_t>(b & ~b_);
    const auto fell = static_cast<std::uint8_t>(b_ & ~b);
    b_ = b;
    if ((rose & kRaise) != 0) {
      base_ += kSupply;
    }
    if ((fell & kRaise) != 0) {
      base_ = std::max<std::int64_t>(base_ - kSupply, 0); // a diode keeps it from going below
    }
    if ((rose & kPump) != 0) {
      base_ += std::max<std::int64_t>(kSupply + emitter() - 2 * kDiode - base_, 0) * kPumpCapacitor / kCapacitor;
    }
    base_ = std::min(base_, kSupply);
  }
  void millisecond() { base_ -= base_ / kMilliseconds; }

  // Of kSpeakerFull.
  [[nodiscard]] int level() const {
    std::int64_t micro_siemens = 0;               // to ground
    micro_siemens += (b_ & 0x20) == 0 ? 15 : 0;   // 68K
    micro_siemens += (b_ & 0x40) == 0 ? 83 : 0;   // 12K
    micro_siemens += (b_ & 0x80) == 0 ? 1000 : 0; // 1K
    constexpr std::int64_t kFromEmitter = 179;    // 5.6K
    const std::int64_t divided = emitter() * kFromEmitter / (kFromEmitter + micro_siemens);
    const std::int64_t out = std::max<std::int64_t>(divided - 2 * kDiode, 0);
    return static_cast<int>(out * handhelds::Game::kSpeakerFull / (kSupply - 3 * kDiode));
  }

  void clear() {
    base_ = 0;
    b_ = 0xFF;
  }
  void sync_state(emu::StateArchive& archive) {
    archive.sync("base", base_);
    archive.sync("b", b_);
  }

private:
  static constexpr std::uint8_t kRaise = 0x01;
  static constexpr std::uint8_t kPump = 0x08;
  static constexpr std::int64_t kSupply = 5'000'000; // microvolts
  static constexpr std::int64_t kDiode = 600'000;
  static constexpr std::int64_t kCapacitor = 4'700; // nanofarads
  static constexpr std::int64_t kPumpCapacitor = 100;
  static constexpr std::int64_t kMilliseconds = 660; // of C2 with R11 and the transistor's base

  [[nodiscard]] std::int64_t emitter() const { return std::max<std::int64_t>(base_ - kDiode, 0); }

  std::int64_t base_ = 0; // the transistor's
  std::uint8_t b_ = 0xFF;
};

} // namespace vitrine::cores::pic165x
