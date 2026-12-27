// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/controllers/wd1793/wd1793.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/flux_disk.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::lynx {

// The Lynx's disk interface (the 96K and 128K): an FD1793 at ports &50-&57 - status, track, sector and data
// for reading, command, track, sector and data for writing - and a control latch at &58 (bits 0-1 the drive,
// 2 the side, 3 the motor, 4 the DOS ROM's bank). After MAME's camplynx driver (the FD1793 at 24 MHz / 24 =
// 1 MHz; the 5.25" quad-density drives).
class Disk {
public:
  explicit Disk(std::int64_t fdc_clock_hz = 1'000'000);

  void set_drive_count(int n) { drive_count_ = n < 2 ? 1 : 2; }
  [[nodiscard]] int drive_count() const { return drive_count_; }

  // Ports &50-&53 (read) and &54-&57 (write).
  bool read(int port, std::int64_t cycle, std::uint8_t& value);
  bool write(int port, std::uint8_t value, std::int64_t cycle);

  // The control latch at &58.
  void control(std::uint8_t value, std::int64_t cycle);
  [[nodiscard]] std::uint8_t control() const { return control_; }

  void catch_up(std::int64_t cycle);
  void reset(std::int64_t cycle);

  [[nodiscard]] devices::FloppyDrive& drive(int d) { return drives_[static_cast<std::size_t>(d & 1)]; }
  [[nodiscard]] const devices::FloppyDrive& drive(int d) const { return drives_[static_cast<std::size_t>(d & 1)]; }
  [[nodiscard]] bool busy() const { return fdc_.active() || drives_[0].motor_on || drives_[1].motor_on; }

  void sync_state(emu::StateArchive& ar);

private:
  devices::Wd1793 fdc_;
  // a 5.25" quad-density drive: 80 tracks, two sides, 6 ms a step
  static devices::FloppyDriveProfile drive_profile() { return devices::FloppyDriveProfile::kFloppy525; }
  std::array<devices::FloppyDrive, 2> drives_{devices::FloppyDrive(drive_profile()),
                                              devices::FloppyDrive(drive_profile())};
  int drive_count_ = 2;
  int selected_ = -1;
  int side_ = 0;
  std::uint8_t control_ = 0;
  std::int64_t last_ = 0;
};

// A .ldf image (PALE's Lynx disk): the 512 bytes of each sector and track in order, 10 sectors of 512 bytes
// per track - 40 single-sided tracks (200K) or 80 double-sided ones (800K). Throws devices::DiskFormatError.
[[nodiscard]] devices::FluxDisk load_ldf(std::span<const std::uint8_t> data);
// A disk the machine wrote to as an .ldf, or as an extended DSK when it has something an .ldf has no room for.
[[nodiscard]] devices::WrittenDisk written_ldf(const devices::FluxDisk& disk);

} // namespace vitrine::cores::lynx
