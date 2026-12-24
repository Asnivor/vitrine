// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/cpm/floppy_board.h"

#include <algorithm>
#include <cstddef>
#include <span>

namespace vitrine::cores::cpm {

namespace {

constexpr std::int64_t kRunDownsPerSecond = 4; // a turn and a quarter: an estimate
// How long BUSY shows at the least. The ROMs wait for 16 or 45 us before they look for it (the data sheet's times at
// 1 MHz), and the Executive's takes a restore whose BUSY it never saw for an error.
constexpr int kShortestCommandUs = 100;

} // namespace

FloppyBoard::FloppyBoard(std::array<devices::FloppyDrive, 2>& drives, std::int64_t cpu_hz, Options options)
    : drives_(drives), run_down_(cpu_hz / kRunDownsPerSecond) {
  fdc_.drives = {&drives_[0], &drives_[1]};
  switch (options.chip) {
  case Chip::kWd1793: fdc_.set_1793(true); break;
  case Chip::kWd1797: fdc_.set_2797(true); break;
  case Chip::kFd1771: fdc_.set_1771(true); break;
  }
  fdc_.set_external_motor(true);
  if (options.drives_ready) {
    fdc_.set_drive_ready(true);
  } else {
    fdc_.set_force_ready(true);
  }
  fdc_.set_type1_commit_us(kShortestCommandUs);
  fdc_.set_force_keeps_whole_sector(true);
  fdc_.configure_timing(cpu_hz);
  fdc_.reset();
  fdc_.select(-1, 0, true);
}

void FloppyBoard::catch_up(std::int64_t now) {
  constexpr std::int64_t kLongest = 100'000;
  while (last_ < now) {
    auto step = std::min(now - last_, kLongest);
    for (const auto stops_at : stops_at_) {
      if (stops_at != 0) {
        step = std::min(step, stops_at - last_);
      }
    }
    fdc_.clock(static_cast<int>(step));
    last_ += step;
    for (std::size_t drive = 0; drive < stops_at_.size(); ++drive) {
      if (stops_at_[drive] != 0 && last_ >= stops_at_[drive]) {
        drives_[drive].motor_on = false;
        stops_at_[drive] = 0;
      }
    }
  }
}

void FloppyBoard::select(int drive, int side, bool double_density, std::int64_t now) {
  catch_up(now);
  fdc_.select(drive, side, double_density);
}

void FloppyBoard::set_motor(int drive, bool on, std::int64_t now) {
  const auto index = static_cast<std::size_t>(drive & 1);
  auto& turning = drives_[index].motor_on;
  const bool motor = turning && stops_at_[index] == 0;
  if (motor == on) {
    return;
  }
  catch_up(now);
  if (on) {
    turning = true;
    stops_at_[index] = 0;
  } else {
    stops_at_[index] = now + run_down_;
  }
}

void FloppyBoard::set_eight_inch(bool on, std::int64_t now) {
  catch_up(now);
  fdc_.set_high_density(on);
}

std::uint8_t FloppyBoard::read(int reg, std::int64_t now) {
  catch_up(now);
  return fdc_.read(reg);
}

void FloppyBoard::write(int reg, std::uint8_t value, std::int64_t now) {
  catch_up(now);
  fdc_.write(reg, value);
}

void FloppyBoard::reset(std::int64_t now) {
  catch_up(now);
  fdc_.reset();
}

void FloppyBoard::sync_state(emu::StateArchive& ar) {
  ar.section("floppy_board", 1, [&] {
    ar.sync("last", last_);
    ar.sync_array("stops_at", std::span(stops_at_));
    fdc_.sync_state(ar);
  });
}

} // namespace vitrine::cores::cpm
