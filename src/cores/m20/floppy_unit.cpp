// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/m20/floppy_unit.h"

#include <algorithm>
#include <span>

namespace vitrine::cores::m20 {
namespace {

constexpr int kShortestCommandUs = 100; // how long BUSY shows at the least
constexpr std::uint8_t kSingleDensity = 0x08;

} // namespace

FloppyUnit::FloppyUnit(std::array<devices::FloppyDrive, kDrives>& drives, std::int64_t clock_hz)
    : drives_(drives), run_down_(clock_hz) {
  controller_.drives = {&drives_[0], &drives_[1]};
  controller_.set_2797(true);
  controller_.set_external_motor(true);
  controller_.set_drive_ready(true);
  controller_.set_type1_commit_us(kShortestCommandUs);
  controller_.configure_timing(clock_hz);
  controller_.reset();
  controller_.select(-1, 0, true);
}

void FloppyUnit::reset(std::int64_t now) {
  run_to(now);
  controller_.reset();
  write_latch(0, now);
}

void FloppyUnit::write_latch(std::uint8_t value, std::int64_t now) {
  run_to(now);
  int selected = -1;
  for (std::size_t drive = 0; drive < kDrives; ++drive) {
    if ((value >> drive & 1) != 0) {
      selected = static_cast<int>(drive);
      drives_[drive].motor_on = true;
      stops_at_[drive] = 0;
    } else if (drives_[drive].motor_on && stops_at_[drive] == 0) {
      stops_at_[drive] = now + run_down_;
    }
  }
  controller_.select(selected, controller_.selected_side(), (value & kSingleDensity) == 0);
}

std::uint8_t FloppyUnit::read(int reg, std::int64_t now) {
  run_to(now);
  return controller_.read(reg);
}

void FloppyUnit::write(int reg, std::uint8_t value, std::int64_t now) {
  run_to(now);
  controller_.write(reg, value);
}

void FloppyUnit::run_to(std::int64_t now) {
  while (time_ < now) {
    auto end = now;
    for (const auto stop : stops_at_) {
      if (stop > time_) {
        end = std::min(end, stop);
      }
    }
    controller_.clock(static_cast<int>(end - time_));
    time_ = end;
    for (std::size_t drive = 0; drive < kDrives; ++drive) {
      if (stops_at_[drive] != 0 && time_ >= stops_at_[drive]) {
        drives_[drive].motor_on = false;
        stops_at_[drive] = 0;
      }
    }
  }
}

void FloppyUnit::sync_state(emu::StateArchive& archive) {
  archive.section("floppy_unit", 1, [&] {
    archive.sync("time", time_);
    archive.sync_array("stops_at", std::span(stops_at_));
    controller_.sync_state(archive);
  });
}

} // namespace vitrine::cores::m20
