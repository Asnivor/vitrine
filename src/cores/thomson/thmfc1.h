// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/drives/floppy_drive.h"

#include <array>

namespace vitrine::cores::thomson {
// The drive's flux tracks stay immutable. Reserve a sector overlay at mount
// time so completing a write never allocates in the CPU loop.
class SectorWrites {
public:
  static constexpr int kSize = 256;
  static constexpr int kSectors = 16;
  static constexpr int kTracks = 80;
  static constexpr int kCount = kTracks * 2 * kSectors;
  using Sector = std::array<std::uint8_t, kSize>;
  static int index(int track, int side, int sector);
  const Sector* get(int index) const;
  void put(int index, const Sector& data);
  bool changed() const;
  void sync_state(emu::StateArchive& archive);

private:
  std::array<std::uint8_t, kCount> dirty_{};
  std::array<Sector, kCount> sectors_{};
};

// THMFC1 in the TO8 family and the CD 90-351. At each 1 MHz E clock the
// selected drive advances by half an MFM cell at 300 rpm. A sync mark sets where the bytes begin, as on a real
// disk they fall anywhere, and one follows every 16 cells.
// The 6809 polls STAT0 and consumes sync, mark, data and CRC through RDATA.
class Thmfc1 {
public:
  using Drives = std::array<devices::FloppyDrive, 2>;
  std::array<std::shared_ptr<SectorWrites>, 2> writes_;
  void tick(Drives& drives);
  std::uint8_t read(int reg, bool effects, const Drives& drives);
  void write(int reg, std::uint8_t value, Drives& drives);
  void sync_state(emu::StateArchive& archive);

private:
  void transfer(const devices::MfmTrack& track, int position);
  SectorWrites::Sector buffer_{};
  int written_ = 0;
  int cell_ = -1;      // the cell last under the head
  int until_byte_ = 0; // cells to the next byte; 0 while looking for a sync mark, -1 at the next 16th cell
  std::array<int, 2> coast_{};
  int selected_ = -1, remaining_ = 0, timeout_ = 0;
  std::uint8_t control_ = 0, format_ = 0, track_ = 0, sector_ = 0;
  std::uint8_t status_ = 8, data_ = 0, command_ = 0;
  std::uint16_t crc_ = 0;
};
} // namespace vitrine::cores::thomson
