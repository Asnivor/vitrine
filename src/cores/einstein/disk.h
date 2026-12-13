// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::einstein {

// The Einstein's floppy controller: a WD1770-PH at ports &18-&1B, its drives selected by a latch at &23 (bits 0-3
// the drive, bit 4 the side). The TC-01 has one 3" single-sided 40-track drive (a second is an option); the disk
// runs at 250 kbit/s in MFM (double density). After MAME's einstein driver (IC i042, the WD1770 at 8 MHz; the
// clock here is the CPU's, for the chip's timing).
class Disk {
public:
  explicit Disk(std::int64_t cpu_hz);

  void set_drive_count(int n) { drive_count_ = n < 2 ? 1 : 2; }
  [[nodiscard]] int drive_count() const { return drive_count_; }

  // Ports &18-&1B: status/command, track, sector, data.
  bool read(int port, std::int64_t cycle, std::uint8_t& value);
  bool write(int port, std::uint8_t value, std::int64_t cycle);
  // The drive-select latch at &23.
  void select_drives(std::uint8_t value, std::int64_t cycle);

  void catch_up(std::int64_t cycle);
  void reset(std::int64_t cycle);

  [[nodiscard]] devices::FloppyDrive& drive(int d) { return drives_[static_cast<std::size_t>(d & 1)]; }
  [[nodiscard]] const devices::FloppyDrive& drive(int d) const { return drives_[static_cast<std::size_t>(d & 1)]; }
  [[nodiscard]] bool busy() const { return fdc_.busy() || fdc_.motor_on(); }
  [[nodiscard]] int selected_drive() const { return selected_; }

  void sync_state(emu::StateArchive& ar);

private:
  devices::Wd1772 fdc_;
  // a 3" single-sided 40-track drive (Teac FD-30A class): 300 rpm, 400 ms to speed, 12 ms a step
  static devices::FloppyDriveProfile drive_profile() { return {40, 1, 300, 400, 12, 15}; }
  std::array<devices::FloppyDrive, 2> drives_{devices::FloppyDrive(drive_profile()),
                                              devices::FloppyDrive(drive_profile())};
  int drive_count_ = 1;
  int selected_ = -1;
  int side_ = 0;
  std::int64_t last_ = 0;
};

// An Einstein disk image: an extended or plain CPC/DSK (what TOSEC's Einstein set holds), or the raw sectors of a
// 40-track single-sided 10 x 512K disk. Throws devices::DiskFormatError.
[[nodiscard]] devices::FluxDisk load_einstein_disk(std::span<const std::uint8_t> data, std::string_view name);
// A disk the machine wrote to, as an extended DSK.
[[nodiscard]] std::vector<std::uint8_t> dsk_from_flux(const devices::FluxDisk& disk);

} // namespace vitrine::cores::einstein
