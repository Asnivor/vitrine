// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/cpm/floppy_board.h"

#include <algorithm>
#include <cstddef>

namespace vitrine::cores::cpm {

FloppyBoard::FloppyBoard(std::array<devices::FloppyDrive, 2>& drives, std::int64_t cpu_hz) : drives_(drives) {
  fdc_.drives = {&drives_[0], &drives_[1]};
  fdc_.set_1793(true);
  fdc_.set_external_motor(true);
  fdc_.set_force_ready(true);
  fdc_.configure_timing(cpu_hz);
  fdc_.reset();
  fdc_.select(-1, 0, true);
}

void FloppyBoard::catch_up(std::int64_t now) {
  constexpr std::int64_t kLongest = 100'000;
  while (last_ < now) {
    const auto step = std::min(now - last_, kLongest);
    fdc_.clock(static_cast<int>(step));
    last_ += step;
  }
}

void FloppyBoard::select(int drive, int side, bool double_density, std::int64_t now) {
  catch_up(now);
  fdc_.select(drive, side, double_density);
}

void FloppyBoard::set_motor(int drive, bool on, std::int64_t now) {
  auto& motor = drives_[static_cast<std::size_t>(drive & 1)].motor_on;
  if (motor != on) {
    catch_up(now);
    motor = on;
  }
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
    fdc_.sync_state(ar);
  });
}

} // namespace vitrine::cores::cpm
