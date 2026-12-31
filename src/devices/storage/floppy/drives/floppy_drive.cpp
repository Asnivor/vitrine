// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/drives/floppy_drive.h"

#include <algorithm>

namespace vitrine::devices {

const FloppyDriveProfile FloppyDriveProfile::kGeneric{};
const FloppyDriveProfile FloppyDriveProfile::kEme150{40, 1, 300, 1000, 12, 15};
const FloppyDriveProfile FloppyDriveProfile::kFloppy525Pc360{40, 2, 300, 500, 6, 15, 41};
const FloppyDriveProfile FloppyDriveProfile::kFloppy35{80, 2, 300, 400, 3, 15};
const FloppyDriveProfile FloppyDriveProfile::kFloppy525{80, 2, 300, 500, 6, 15};
const FloppyDriveProfile FloppyDriveProfile::kFloppy2Hd{80, 2, 360, 500, 3, 15};

int FloppyDrive::cycles_per_revolution() {
  if (cycles_per_rev_ == 0) {
    configure_timing(cpu_hz_);
  }
  return cycles_per_rev_;
}

void FloppyDrive::configure_timing(std::int64_t cpu_clock_hz) {
  cpu_hz_ = cpu_clock_hz > 0 ? cpu_clock_hz : 3'546'900;
  const int rpm = profile_.rpm > 0 ? profile_.rpm : 300;
  cycles_per_rev_ = std::max(1, static_cast<int>(cpu_hz_ * 60 / rpm));  // 300 rpm: 200 ms a turn
  index_window_ = std::max(1, cycles_per_rev_ / 100);                   // about a 2 ms index pulse
  cycles_spin_up_ = static_cast<int>(cpu_hz_ * (profile_.spin_up_ms > 0 ? profile_.spin_up_ms : 1000) / 1000);
}

void FloppyDrive::clock_slow(int cpu_cycles) {
  if (cycles_per_rev_ == 0) {
    configure_timing(cpu_hz_);
  }
  if (!motor_on) {
    spin_up_ = 0;  // spins down (taken as immediate)
    return;
  }
  if (spin_up_ < cycles_spin_up_) {
    spin_up_ += cpu_cycles;
    return;
  }
  rotation_ += cpu_cycles;
  while (rotation_ >= cycles_per_rev_) {
    rotation_ -= cycles_per_rev_;
  }
}

void FloppyDrive::continue_from(const FloppyDrive& other) {
  profile_.rpm = other.profile_.rpm;
  configure_timing(cpu_hz_);
  motor_on = other.motor_on;
  cylinder_ = other.cylinder_;
  const auto scaled = [](int position, int from, int to) {
    return from > 0 ? static_cast<int>(static_cast<std::int64_t>(position) * to / from) : 0;
  };
  spin_up_ = other.at_speed() ? cycles_spin_up_ : scaled(other.spin_up_, other.cycles_spin_up_, cycles_spin_up_);
  rotation_ = scaled(other.rotation_, other.cycles_per_rev_, cycles_per_rev_);
}

void FloppyDrive::sync_state(emu::StateArchive& ar) {
  ar.section("FloppyDrive", 1, [&] {
    ar.sync("motor_on", motor_on);
    ar.sync("cylinder", cylinder_);
    ar.sync("rotation", rotation_);
    ar.sync("spin_up", spin_up_);
  });
}

} // namespace vitrine::devices
