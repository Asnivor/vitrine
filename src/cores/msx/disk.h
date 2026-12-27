// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::msx {

// The disk interface of the Philips and Sony MSX machines and drives (the VY-0010, the HB-701FD's built-in one, the
// NMS 8245's...): a WD2793 and a drive latch mapped into its disk ROM's slot at &7FF8-&7FFF, with one or two 3.5"
// double-sided 80-track drives. Its layout, read from the disk ROMs' own code (Sony's HB-701FD's):
//   &7FF8 the WD2793's status (read) and command (write); &7FF9 its track register; &7FFA its sector register;
//   &7FFB its data register;
//   &7FFC bit 0 the side;
//   &7FFD bits 0-1 the drive (0 A, 1 B, otherwise none), bit 7 the motor (bits 2 and 6 the drive's LED and its
//   "in use" line, read back as written);
//   &7FFF read: bit 6 the FDC's INTRQ, bit 7 its DRQ, both low when active (the ROM's ADD A,A : RET P : JP C).
// The FDC's INTRQ goes nowhere else: the ROM polls.
class DiskInterface {
public:
  // tc8566: Panasonic's TC8566AF (a uPD765 with its own registers) in place of the WD2793. banked: the MSX turbo R's
  // form of that, its registers at &7FF0-&7FF5 with one for the bank of the 64K disk ROM.
  explicit DiskInterface(std::int64_t cpu_hz, bool tc8566 = false, bool banked = false);

  void set_drive_count(int n) {
    drive_count_ = n < 2 ? 1 : 2;
    if (tc8566_) {
      upd765_.drives[1] = drive_count_ == 2 ? &drives_[1] : nullptr; // (no phantom second drive)
    }
  }
  [[nodiscard]] int drive_count() const { return drive_count_; }
  [[nodiscard]] std::size_t rom_bank() const { return rom_bank_; }
  // A disk went in or out (the turbo R's interface tells the ROM).
  void disk_changed(int d) {
    changed_[static_cast<std::size_t>(d & 1)] = true;
    changed_at_[static_cast<std::size_t>(d & 1)] = drive(d).steps_taken;
  }

  // An access to &7FF8-&7FFF (false: not the interface's register).
  bool read(std::uint16_t address, std::int64_t cycle, std::uint8_t& value);
  bool write(std::uint16_t address, std::uint8_t value, std::int64_t cycle);
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const;

  void catch_up(std::int64_t cycle);
  void reset(std::int64_t cycle);

  [[nodiscard]] devices::FloppyDrive& drive(int d) { return drives_[static_cast<std::size_t>(d & 1)]; }
  [[nodiscard]] const devices::FloppyDrive& drive(int d) const { return drives_[static_cast<std::size_t>(d & 1)]; }
  [[nodiscard]] bool busy() const { return tc8566_ ? upd765_.active() : fdc_.busy(); }

  void sync_state(emu::StateArchive& ar);

private:
  void select();
  bool read_banked(int reg, std::uint8_t& value);
  bool write_banked(int reg, std::uint8_t value);
  void write_output_register(std::uint8_t value);
  // The drive's disk-change line: held until the head steps with a disk in.
  [[nodiscard]] bool change_line(int d) const {
    const auto i = static_cast<std::size_t>(d);
    return drives_[i].disk == nullptr || (changed_[i] && drives_[i].steps_taken == changed_at_[i]);
  }

  bool tc8566_;
  bool banked_;
  std::uint8_t rom_bank_ = 0;
  std::array<bool, 2> changed_{true, true};
  std::array<std::uint64_t, 2> changed_at_{};
  devices::Upd765 upd765_; // the TC8566AF's core (when tc8566_)
  devices::Wd1772 fdc_;    // as a WD1793
  std::array<devices::FloppyDrive, 2> drives_{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy35),
                                              devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy35)};
  std::uint8_t side_ = 0, control_ = 0x03;
  int drive_count_ = 1;
  std::int64_t last_ = 0;
};

// An MSX disk image: a raw .dsk (the sectors in order, cylinder by cylinder and side by side, 512 bytes, 9 or 8 a
// track: 720K, 360K, 640K, 320K, or 40 tracks: 180K, 160K) or an extended DSK. Throws devices::DiskFormatError.
[[nodiscard]] devices::FluxDisk load_msx_disk(std::span<const std::uint8_t> data);
// A disk the machine wrote to, as a raw .dsk of the same shape.
[[nodiscard]] std::vector<std::uint8_t> dsk_from_flux(const devices::FluxDisk& disk);

} // namespace vitrine::cores::msx
