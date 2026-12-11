// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/controllers/wd1793/wd1793.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::mtx {

// Memotech's SDX disk controller: a WD1793-family FDC (an MB8877 or WD2793, clocked at 1 MHz) at ports &10-&13
// and a drive latch and status port at &14, with one or two 5.25" (or 3.5") 80-track double-sided drives. (MAME's
// sdx.cpp and MEMU's sdxfdc.c, read for the wiring.)
//
// &14 written: bit 0 the drive, bit 1 the side, bit 2 the motor, bit 3 "motor ready", bit 4 double density.
// &14 read: bits 0-3 the drive's configuration links (0 head-load solenoid fitted, 1 single-sided, 2 40-track,
// 3 one drive only: MEMU's reading of them), bit 5 the drive ready, bit 6 the FDC's INTRQ, bit 7 its DRQ. INTRQ
// goes nowhere else: the SDX's ROM polls.
class Sdx {
public:
  explicit Sdx(std::int64_t cpu_hz);

  void set_drive_count(int n) { drive_count_ = n < 2 ? 1 : 2; }
  [[nodiscard]] int drive_count() const { return drive_count_; }

  // Ports &10-&14 (false: not the SDX's).
  bool read(int port, std::int64_t cycle, std::uint8_t& value);
  bool write(int port, std::uint8_t value, std::int64_t cycle);

  // The FDC and the drives run up to `cycle`.
  void catch_up(std::int64_t cycle);
  void reset(std::int64_t cycle);

  [[nodiscard]] devices::FloppyDrive& drive(int d) { return drives_[static_cast<std::size_t>(d & 1)]; }
  [[nodiscard]] const devices::FloppyDrive& drive(int d) const { return drives_[static_cast<std::size_t>(d & 1)]; }
  [[nodiscard]] bool busy() const { return fdc_.active(); }
  [[nodiscard]] int selected() const { return control_ & 1; }

  void sync_state(emu::StateArchive& ar);

private:
  devices::Wd1793 fdc_;
  std::array<devices::FloppyDrive, 2> drives_{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525),
                                              devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525)};
  std::uint8_t control_ = 0;
  int drive_count_ = 2;
  std::int64_t last_ = 0;
};

// An MTX disk image: a .mfloppy (MEMU's and MAME's: the sectors in order, cylinder by cylinder and side by side,
// 16 of 256 bytes a track: type 07 is 80 cylinders, 640K; type 03 40, 320K; a single-sided one half that), or an
// extended DSK. Throws devices::DiskFormatError.
[[nodiscard]] devices::FluxDisk load_mtx_disk(std::span<const std::uint8_t> data, std::string_view name);
// A disk the machine wrote to, as a .mfloppy.
[[nodiscard]] std::vector<std::uint8_t> mfloppy_from_flux(const devices::FluxDisk& disk);

} // namespace vitrine::cores::mtx
