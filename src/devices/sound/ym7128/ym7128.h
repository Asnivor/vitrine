// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: 86Box @ be2200c23e src/sound/snd_ym7128.c, src/include/86box/snd_ym7128.h (GPL-2.0-or-later), Copyright
// the 86Box contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// Yamaha's YM7128, the "surround processor": a tenth of a second of delay with nine taps, one of which goes back in,
// and eight for each side.
class Ym7128 {
public:
  static constexpr int kRate = 23'550; // samples a second

  void reset() { *this = {}; }
  // The serial port: a bit is taken as the clock rises. With `word` low it is a register's number, high its value, and
  // each counts when that pin changes.
  void set_pins(bool data, bool clock, bool word);
  // One sample in, one for each side out.
  std::array<int, 2> step(int sample);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kDelay = 2400;
  static constexpr std::size_t kSides = 2;
  static constexpr std::size_t kTaps = 8;
  // The registers: how loud each tap is for each side, four more levels, the filter and the taps' places.
  static constexpr std::size_t kIn = 16, kBack = 17, kOut = 18, kFilter = 20, kPlaces = 22, kRegisters = 31;

  [[nodiscard]] std::int64_t delayed(std::size_t tap) const;

  std::array<std::uint8_t, kRegisters> registers_{};
  std::uint8_t shifted_ = 0;
  std::uint8_t selected_ = 0;
  bool clock_ = false;
  bool word_ = false;
  std::array<std::int32_t, kDelay> memory_{};
  std::uint32_t place_ = 0;
  std::int32_t before_ = 0; // the filter's
};

} // namespace vitrine::devices
