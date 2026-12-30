// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::cgenie {

// The EG2013 disk controller: an 8K DOS ROM at &C000-&DFFF (the core holds it) and a Western Digital
// WD2793 memory-mapped at &FFE0-&FFEF, as MAME's floppy.cpp. The chip is a WD2793 in MAME (a WD1772
// with a data separator); Vitrine's Wd1793 is the nearest part, and it takes the same commands and
// drives the same 5.25" drives.
//
// The registers, at the low nibble of &FF00-&FFFF (A4-A7 don't matter, MAME's mirror(0x10)):
//   &x0 read the interrupt status (bit 7 the 25 ms timer, bit 6 the FDC's INTRQ; reading clears the
//       timer) and write the drive/side select (bits 0-3 drive 0-3, bit 4 side; a selected drive's
//       motor runs);
//   &xC the WD2793's status (read) and command (write; &FE/&FF set single or double density instead);
//   &xD the track register; &xE the sector register; &xF the data register.
class Disk {
public:
  explicit Disk(std::int64_t cpu_hz);

  void set_drive_count(int drive_count) { drive_count_ = drive_count < 2 ? 1 : 2; }

  // A memory-mapped access in &FF00-&FFFF (false: not the controller's).
  bool read(std::uint16_t address, std::int64_t cycle, std::uint8_t& value);
  bool write(std::uint16_t address, std::uint8_t value, std::int64_t cycle);

  void catch_up(std::int64_t cycle);
  void reset(std::int64_t cycle);

  [[nodiscard]] devices::FloppyDrive& drive(int drive) {
    return drives_[static_cast<std::size_t>(drive & 1)];
  }
  [[nodiscard]] const devices::FloppyDrive& drive(int drive) const {
    return drives_[static_cast<std::size_t>(drive & 1)];
  }
  [[nodiscard]] int drive_count() const { return drive_count_; }
  [[nodiscard]] bool busy() const { return fdc_.busy(); }

  void sync_state(emu::StateArchive& ar);
  // The controller's IRQ line (the timer or the FDC's INTRQ), the CPU's /INT.
  [[nodiscard]] bool irq_asserted() const { return irq_status_ != 0; }

private:
  struct Host final : devices::FdcHost {
    Disk* disk = nullptr;
    void on_fdc_interrupt(bool on) override;
  };
  static constexpr std::uint8_t kIrqWdc = 0x40;
  static constexpr std::uint8_t kIrqTimer = 0x80;
  void select();
  [[nodiscard]] bool ours(std::uint16_t address) const;

  Host host_;
  devices::Wd1772 fdc_; // as a WD1793
  std::array<devices::FloppyDrive, 2> drives_{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525),
                                              devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525)};
  std::int64_t cpu_hz_ = 2'216'808;
  std::int64_t last_ = 0;
  std::int64_t timer_next_ = 0;
  std::uint8_t control_ = 0; // the drive/side latch
  std::uint8_t irq_status_ = 0;
  bool dden_ = true;
  int drive_count_ = 1;
};

// A disk image for the controller: an extended .dsk through the shared reader, or a raw sector
// image of 40 tracks, one side (9 x 512 or 16 x 256 bytes a track). Throws DiskFormatError.
[[nodiscard]] devices::FluxDisk load_cgenie_disk(std::span<const std::uint8_t> data);
// The disk as the machine left it: an Extended DSK, which keeps the sectors' IDs and status.
[[nodiscard]] std::vector<std::uint8_t> cgenie_disk_image(const devices::FluxDisk& disk);

} // namespace vitrine::cores::cgenie
