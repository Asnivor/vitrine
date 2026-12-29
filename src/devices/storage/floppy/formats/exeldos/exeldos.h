// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/formats/disk_formats.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// ExelDOS, of Exelvision's Exeldisk: 80 tracks of 16 sectors of 256 bytes, numbered from 0, on one side or two.
//
// Space is given out in units of two sectors. Unit 0 has the marks A5 5A 55 AA 00 FF, and from byte 16 a bit for each
// unit that is taken. Unit 1 begins the catalogue: D0 0D, 28 entries of 18 bytes (a name of 13 characters, an extension
// of three and the unit of the file's descriptor), and the unit that the catalogue goes on in. A descriptor is FD, flags,
// the number of records and their length, and from byte 13 the file's pieces, each a unit and a number of units. A disk
// that starts has the DOS on tracks 0 and 1 of the first side.
struct ExelDosFile {
  struct Piece {
    std::size_t unit = 0, units = 0;
  };
  std::string name, extension;
  bool write_protected = false, delete_protected = false, relative = false;
  std::size_t records = 0, record_length = 0;
  std::size_t descriptor = 0; // its unit
  std::vector<Piece> pieces;

  [[nodiscard]] std::size_t units() const; // without the descriptor
};

struct ExelDos {
  static constexpr std::size_t kSector = 256, kTrackSectors = 16, kTracks = 80;
  static constexpr std::size_t kUnit = 2 * kSector, kSide = kTracks * kTrackSectors * kSector;
};

// `sides`: 1 or 2.
[[nodiscard]] DiskGeometry exeldos_geometry(int sides);
// Whether an image of `size` bytes, which begins with `start`, is an ExelDOS disk.
[[nodiscard]] bool is_exeldos_disk(std::span<const std::uint8_t> start, std::uint64_t size);
// The files of a whole disk, in the catalogue's order; a damaged entry has no pieces.
[[nodiscard]] std::vector<ExelDosFile> exeldos_files(std::span<const std::uint8_t> disk);
// What a file's units hold.
[[nodiscard]] std::vector<std::uint8_t> exeldos_read(std::span<const std::uint8_t> disk, const ExelDosFile& file);
// The sectors of an ExelDOS disk in any image Vitrine reads, one after another; empty if it is none.
[[nodiscard]] std::vector<std::uint8_t> exeldos_sectors(std::span<const std::uint8_t> image);
[[nodiscard]] bool exeldos_unit_taken(std::span<const std::uint8_t> disk, std::size_t unit);

} // namespace vitrine::devices
