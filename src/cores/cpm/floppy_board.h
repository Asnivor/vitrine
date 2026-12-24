// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::cores::cpm {

// The floppy side of the Osborne's and the Kaypro's boards: a WD1793 (or Fujitsu's MB8877, the same chip) at 1 MHz
// whose READY is tied, with latches that choose the drive, the side, the density and the motors.
class FloppyBoard {
public:
  FloppyBoard(std::array<devices::FloppyDrive, 2>& drives, std::int64_t cpu_hz);

  // The latches. `drive` -1: none. A motor that is turned off runs on for a moment: the Executive's ROM lets go of the
  // drive for some microseconds at a time to see whether the other one's disk was changed.
  void select(int drive, int side, bool double_density, std::int64_t now);
  void set_motor(int drive, bool on, std::int64_t now);

  // 0 status and command, 1 track, 2 sector, 3 data.
  [[nodiscard]] std::uint8_t read(int reg, std::int64_t now);
  void write(int reg, std::uint8_t value, std::int64_t now);
  [[nodiscard]] std::uint8_t peek(int reg) const { return fdc_.peek(reg); }
  [[nodiscard]] bool intrq() const { return fdc_.intrq(); }
  [[nodiscard]] bool drq() const { return fdc_.drq(); }
  [[nodiscard]] bool busy() const { return fdc_.busy(); }
  [[nodiscard]] int drive() const { return fdc_.selected_drive(); }

  void catch_up(std::int64_t now);
  void reset(std::int64_t now);
  void sync_state(emu::StateArchive& ar);

private:
  std::array<devices::FloppyDrive, 2>& drives_;
  devices::Wd1772 fdc_;
  std::int64_t run_down_; // cycles that a disk turns for without its motor
  std::int64_t last_ = 0;
  std::array<std::int64_t, 2> stops_at_{}; // when each does; 0: its motor is on, or it has stopped
};

} // namespace vitrine::cores::cpm
