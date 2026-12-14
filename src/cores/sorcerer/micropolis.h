// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <memory>

namespace vitrine::cores::sorcerer {

// The Micropolis disk controller of the Exidy Sorcerer's disk system (the S-100 card at &BE00-&BE03, with the
// Sorcerer's boot ROM at &BC00). Written from MAME's src/mame/exidy/micropolis.cpp (BSD-3-Clause, copyright-holder
// Robbbert) and, for the write side, from the Sorcerer CP/M 2.2 BIOS in the local disks: its sector read/write
// routines drive the controller's ports.
//
// Four memory-mapped ports: &BE00 and &BE01 take the command byte on a write; on a read &BE00 gives the ready bit
// and the sector number now under the head, &BE01 the status (ready, record-found, track 0, write protect) and the
// selected drive; &BE02 and &BE03 read or write the data stream. A sector is 270 bytes: &FF, the track, the
// sector, ten zeroes, the 256-byte data field and a checksum byte. The controller presents the sectors in turn as
// the disk turns: a read of &BE00 advances the sector number, which MAME found the boot and BIOS polling loops
// expect (3, then 4, modulo 16, so every sector comes round); reading the 270 bytes then reads the sector the
// status named. A command byte's top three bits select: 1 select drive (bits 0-1), 2 interrupt sector (unused),
// 3 step (bit 0 in or out), 4 set write (the next 270 data bytes replace the selected sector), 5 reset controller.
// The drive is a 5.25" single-sided 77-track mechanism, and its motor runs while selected.
class MicropolisController {
public:
  static constexpr int kDrives = 2;  // offered as drives A and B; the command selects 0-3, 2-3 are empty
  static constexpr int kTracks = 77;
  static constexpr int kSectors = 16;
  static constexpr int kRecordBytes = 270;
  static constexpr int kDataOffset = 13;
  static constexpr int kDataBytes = 256;

  struct Drive {
    devices::FloppyDrive mechanism{devices::FloppyDriveProfile{77, 1, 300, 1000, 0, 0}};
    // The current track's sixteen 256-byte sectors, decoded from the disk when the head lands on it.
    const devices::FluxDisk* cached_disk = nullptr;
    int cached_track = -1;
    std::array<std::array<std::uint8_t, kDataBytes>, kSectors> sectors{};
  };

  MicropolisController() = default;

  void reset();
  void set_disk(int drive, std::shared_ptr<devices::FluxDisk> disk);
  void invalidate_caches();

  [[nodiscard]] Drive& drive(int d) { return drives_[static_cast<std::size_t>(d)]; }
  [[nodiscard]] const Drive& drive(int d) const { return drives_[static_cast<std::size_t>(d)]; }
  [[nodiscard]] bool motor_on() const;
  [[nodiscard]] int selected_drive() const { return drive_num_; }

  // &BE00-&BE03 (offset 0-3). Reads of &BE00 advance the sector under the head and latch its data.
  [[nodiscard]] std::uint8_t read(int offset);
  // The debugger's view, without the read of &BE00 advancing the sector or &BE02 taking a byte.
  [[nodiscard]] std::uint8_t peek(int offset) const;
  void write(int offset, std::uint8_t value);

  void sync_state(emu::StateArchive& ar);

private:
  [[nodiscard]] Drive* selected();
  [[nodiscard]] const Drive* selected() const;
  void select_drive(int drive);
  void ensure_track();
  void latch_sector();
  void command(std::uint8_t value);
  void write_data(std::uint8_t value);
  void commit_write();

  int drive_num_ = 0;
  int track_ = 0;
  int sector_ = 0;
  int inv_ = 0;  // MAME's alternating 3/4 sector advance
  std::uint8_t status_ = 0x08;
  std::array<std::uint8_t, kRecordBytes> buffer_{};
  int data_offset_ = kRecordBytes;
  int latched_sector_ = 0;
  bool write_mode_ = false;
  int write_offset_ = 0;
  std::array<std::uint8_t, kRecordBytes> write_buffer_{};
  std::array<Drive, kDrives> drives_{};
};

} // namespace vitrine::cores::sorcerer
