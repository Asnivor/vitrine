// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::cores::m20 {

// The two disk drives and their FD1797 at 1 MHz. A latch selects a drive, whose motor then runs, and the density; the
// controller's own side select output chooses the head. Its READY comes from a one-shot that the selected drive's index
// pulses keep going.
//
// A drive that is let go of turns on for a second: an estimate.
class FloppyUnit {
public:
  static constexpr std::size_t kDrives = 2;

  FloppyUnit(std::array<devices::FloppyDrive, kDrives>& drives, std::int64_t clock_hz);

  void reset(std::int64_t now);
  // The latch: bit 0 selects the first drive, bit 1 the second, bit 3 is single density.
  void write_latch(std::uint8_t value, std::int64_t now);
  // 0 status and command, 1 track, 2 sector, 3 data.
  [[nodiscard]] std::uint8_t read(int reg, std::int64_t now);
  void write(int reg, std::uint8_t value, std::int64_t now);
  [[nodiscard]] bool interrupt() const { return controller_.intrq(); }

  void run_to(std::int64_t now);
  void sync_state(emu::StateArchive& archive);

private:
  std::array<devices::FloppyDrive, kDrives>& drives_;
  devices::Wd1772 controller_;
  std::int64_t run_down_;
  std::int64_t time_ = 0;
  std::array<std::int64_t, kDrives> stops_at_{}; // when a drive that isn't selected does; 0: it has, or it is selected
};

} // namespace vitrine::cores::m20
