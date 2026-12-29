// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <nba/rom/gpio/device.hh>

namespace nba {

// WarioWare: Twisted!'s gyroscope behind its converter, and the motor that it and Drill Dozer have: a pin takes a
// reading, another clocks its 16 bits out from the top, and a third is the motor's.
struct GyroSensor final : GPIODevice {
  static constexpr int kStill = 0x6C0;

  void Reset() override {
    clock = false;
    shift = 0;
    motor = false;
  }

  auto Read() -> int override { return (shift >> 15) << kData; }

  void Write(int value) override {
    if(value & (1 << kSample)) {
      shift = u16(kStill + turn);
    }

    const bool now = value & (1 << kClock);
    if(clock && !now) {
      shift = u16(shift << 1);
    }
    clock = now;
    motor = value & (1 << kMotor);
  }

  // How fast it is turned, in the sensor's steps.
  void SetTurn(int steps) { turn = steps; }
  bool Motor() const { return motor; }

  void Sync(Archive& archive) override {
    archive.sync("directions", port_directions);
    archive.sync("clock", clock);
    archive.sync("shift", shift);
    archive.sync("motor", motor);
  }

private:
  enum Pin {
    kSample = 0,
    kClock = 1,
    kData = 2,
    kMotor = 3
  };

  bool clock = false;
  u16 shift = 0;
  bool motor = false;
  int turn = 0;
};

} // namespace nba
