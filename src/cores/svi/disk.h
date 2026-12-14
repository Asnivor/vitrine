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
#include <vector>

namespace vitrine::cores::svi {

// The SV-801 disk controller in the SVI's expander bus: a WD1793 and two 5.25" drives, its registers at ports &30-&38
// (the service manual's I/O table and MAME's slot_sv801.cpp):
//   &30 the WD1793's status (read) and command (write); &31 its track register; &32 its sector register; &33 its data
//   register; &34 read: bit 6 DRQ, bit 7 INTRQ (both high when active), write: the drive select and motor register
//   (bit 0 drive 0, bit 1 drive 1, bits 2-3 their motors, high = on); &38 write: bit 0 density (0 double, 1 single),
//   bit 1 the side.
class DiskInterface {
public:
  explicit DiskInterface(std::int64_t cpu_hz);

  void set_drive_count(int n) {
    drive_count_ = n < 2 ? 1 : 2;
    if (drive_count_ < 2) {
      select();
    }
  }
  [[nodiscard]] int drive_count() const { return drive_count_; }

  // An access to ports &30-&38 (false: not the controller's).
  bool read(std::uint16_t port, std::int64_t cycle, std::uint8_t& value);
  bool write(std::uint16_t port, std::uint8_t value, std::int64_t cycle);
  [[nodiscard]] std::uint8_t peek(std::uint16_t port) const;

  void catch_up(std::int64_t cycle);
  void reset(std::int64_t cycle);

  [[nodiscard]] devices::FloppyDrive& drive(int d) { return drives_[static_cast<std::size_t>(d & 1)]; }
  [[nodiscard]] const devices::FloppyDrive& drive(int d) const { return drives_[static_cast<std::size_t>(d & 1)]; }
  [[nodiscard]] bool busy() const { return fdc_.active(); }

  void sync_state(emu::StateArchive& ar);

private:
  void select();

  devices::Wd1793 fdc_;
  std::array<devices::FloppyDrive, 2> drives_{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525),
                                              devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525)};
  int drive_count_ = 1;
  std::uint8_t motor_ = 0;
  int side_ = 0;
  bool double_density_ = true;
  std::int64_t last_ = 0;
};

// An SV-801 disk image: a raw .dsk of 40 tracks, single-sided (172032 bytes) or double-sided (346112), track 0 side 0
// 18 sectors of 128 bytes and the rest 17 of 256 (MAME's svi_dsk). The tracks are laid down as MFM: the WD1793 here
// decodes MFM only, so a real SVI disk's FM track 0 is not reproduced (see docs/svi.md).
[[nodiscard]] devices::FluxDisk load_svi_disk(std::span<const std::uint8_t> data);
// An ImageDisk .imd of the same geometry (the track mode is ignored: the sector data is laid out as .dsk and loaded
// the same way).
[[nodiscard]] std::vector<std::uint8_t> svi_dsk_from_imd(std::span<const std::uint8_t> data);
// A disk the machine wrote to, back as the same .dsk.
[[nodiscard]] std::vector<std::uint8_t> svi_dsk_from_flux(const devices::FluxDisk& disk);

} // namespace vitrine::cores::svi
