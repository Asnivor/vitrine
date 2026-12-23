// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices::atari8 {

// An Atari disk as the SIO drive sees it (docs/atari800.md, Disks): numbered sectors (from 1), each with its data
// and, for a copy-protected disk's image (ATX), where it sits on its track and what the drive's controller reports
// reading it. Loaded from ATR, XFD, DCM or ATX; written back as ATR (or ATX for an ATX image).
struct DiskSector {
  std::vector<std::uint8_t> data;
  std::uint16_t position = 0;  // where on the track it starts, in 1/26042 of a revolution (8 us units at 288 rpm)
  std::uint8_t fdc_status = 0;  // the FD1771's status reading it (ATX): bit 3 CRC error, bit 4 record not found,
                                // bit 5 deleted (record type), bit 2 lost data; 0 for a good sector
  bool weak = false;            // has weak bits (reads differently each time)
  std::uint16_t weak_offset = 0;
};

struct DiskTrack {
  std::vector<DiskSector> sectors;  // in their track order; a sector number may appear more than once (ATX)
  std::vector<std::uint8_t> numbers;  // each one's sector number within the track (1-26)
};

class DiskImage {
public:
  enum class Format { Atr, Xfd, Dcm, Atx };

  // Throws std::runtime_error if the image isn't one of the formats.
  [[nodiscard]] static DiskImage load(std::span<const std::uint8_t> image, const std::string& name);
  [[nodiscard]] static bool is_disk(std::span<const std::uint8_t> image, const std::string& name);

  [[nodiscard]] Format format() const { return format_; }
  [[nodiscard]] int sector_size() const { return sector_size_; }  // 128 or 256 (sectors 1-3 are always 128)
  [[nodiscard]] int sector_count() const { return sector_count_; }
  [[nodiscard]] int sectors_per_track() const { return sectors_per_track_; }
  [[nodiscard]] bool enhanced() const { return sector_size_ == 128 && sectors_per_track_ == 26; }
  [[nodiscard]] int size_of(int sector) const { return sector <= 3 ? 128 : sector_size_; }

  // The track and the copy of the sector (an ATX track may have several, or none) for a sector number.
  [[nodiscard]] int track_of(int sector) const { return (sector - 1) / sectors_per_track_; }
  [[nodiscard]] const DiskTrack& track(int t) const { return tracks_[static_cast<std::size_t>(t)]; }
  [[nodiscard]] int tracks() const { return static_cast<int>(tracks_.size()); }

  // Writes a sector (the first copy); false if it doesn't exist.
  bool write(int sector, std::span<const std::uint8_t> data);
  // Formats the disk blank at a density (sector size 128 and 18 or 26 a track, or 256).
  void format(int sector_size, int sectors_per_track);
  [[nodiscard]] bool dirty() const { return dirty_; }
  [[nodiscard]] std::uint64_t changes() const { return changes_; }
  bool write_protected = false;

  // As an ATR file (the format a written disk is saved back as).
  [[nodiscard]] std::vector<std::uint8_t> to_atr() const;
  // The data of a sector's first copy (for tools); empty if none.
  [[nodiscard]] std::span<const std::uint8_t> sector_data(int sector) const;

private:
  void layout(int sector_size, int sectors_per_track, int count);
  [[nodiscard]] DiskSector* first_copy(int sector);

  Format format_ = Format::Atr;
  int sector_size_ = 128;
  int sector_count_ = 720;
  int sectors_per_track_ = 18;
  std::vector<DiskTrack> tracks_;
  bool dirty_ = false;
  std::uint64_t changes_ = 0;
};

// What the disk holds, for the disk panel: its density, its tracks and sectors (an ATX's flagged ones marked), and
// the files of an Atari DOS 2 directory (sectors 361-368).
[[nodiscard]] emu::DiskInfo::Report disk_report(const DiskImage& disk, const std::string& name);

}  // namespace vitrine::devices::atari8
