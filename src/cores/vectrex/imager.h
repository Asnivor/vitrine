// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/miltonbradley/vectrex_m.cpp (the motor, the wheels' colours),
// copyright-holders Mathis Rosenhauer

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::cores::vectrex {

// The 3D Imager: goggles with a wheel, half of it dark, that a motor turns before the eyes. The other half has three
// colours, and while one eye looks through them the other is in the dark. The console sends the motor pulses, and a
// hole in the wheel tells it when a turn is over.
class Imager {
public:
  // Where the colours begin, in 256ths of a turn from where an eye's half does: blue at once, then these two.
  struct Wheel {
    std::uint8_t second = 0;
    std::uint8_t third = 0;
    bool red_before_green = false;
  };

  void reset() {
    speed_ = 0;
    place_ = 0;
  }

  void tick(bool powered) {
    if (++divider_ < kStepCycles) {
      return;
    }
    divider_ = 0;
    // The motor pulls less the faster it turns, and friction holds it back: 10 - 0.31 f turns a second faster each
    // second with power, and 0.04 f slower without
    const std::int64_t pull = powered ? 10 * kTurn - speed_ * 31 / 100 : 0;
    speed_ += (pull - speed_ / 25) * kStepCycles / kClockHz;
    place_ = (place_ + speed_ * kStepCycles / kClockHz) % kTurn;
  }

  // The hole is a degree wide.
  [[nodiscard]] bool at_hole() const { return speed_ > kTurn && place_ < kTurn / 360; }
  [[nodiscard]] std::uint8_t angle() const { return static_cast<std::uint8_t>(place_ >> 24); }

  // An eye sees through its half of the wheel: the right one's comes first.
  [[nodiscard]] static bool is_right(std::uint8_t angle) { return angle < 128; }
  [[nodiscard]] static std::array<int, 3> colour(std::uint8_t angle, const Wheel& wheel) {
    const int into = angle % 128;
    const int part = into < wheel.second ? 0 : into < wheel.third ? 1 : 2;
    if (part == 0) {
      return {0, 0, 256};
    }
    return (part == 1) == wheel.red_before_green ? std::array{256, 0, 0} : std::array{0, 256, 0};
  }

  void sync_state(emu::StateArchive& archive) {
    archive.sync("wheel_speed", speed_);
    archive.sync("wheel_place", place_);
    archive.sync("wheel_divider", divider_);
  }

private:
  static constexpr std::int64_t kTurn = std::int64_t{1} << 32;
  static constexpr int kClockHz = 1'500'000;
  static constexpr int kStepCycles = 64;

  std::int64_t speed_ = 0; // turns a second, kTurn being one
  std::int64_t place_ = 0;
  int divider_ = 0;
};

} // namespace vitrine::cores::vectrex
