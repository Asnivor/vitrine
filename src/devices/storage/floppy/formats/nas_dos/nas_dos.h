// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/formats/disk_formats.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace vitrine::devices {

// NAS-DOS, the Nascom 2's disk system in ROM: 80 tracks of 16 sectors of 256 bytes, each side a disk of its own.
//
// Track 0 begins with a sector of code, which the command ]U runs, or of FF. The next has the disk's name in eight
// characters. The 14 after it are the directory: 16 bytes for a file, with a name of eight (FE first: deleted; FF:
// no more), the addresses to start it at and load it to, its first track and sector, and its length in sectors. A
// file is one piece, and goes on from one track to the next.
struct NasDosFile {
  std::array<std::uint8_t, 8> name{};
  std::uint16_t starts_at = 0, loads_at = 0;
  std::size_t first_sector = 0, sectors = 0; // on its side
};

struct NasDos {
  static constexpr std::size_t kSector = 256, kTrackSectors = 16, kTracks = 80;
  static constexpr std::size_t kSectors = kTracks * kTrackSectors, kSide = kSectors * kSector;
  static constexpr std::size_t kName = kSector, kDirectory = 2 * kSector, kDirectoryEnd = kTrackSectors * kSector;
};

// `sides`: 1 or 2.
[[nodiscard]] DiskGeometry nas_dos_geometry(int sides);
// Whether an image of `size` bytes, which begins with `start`, is a NAS-DOS disk of one side or two.
[[nodiscard]] bool is_nas_dos_disk(std::span<const std::uint8_t> start, std::uint64_t size);
// The file in a place of the directory, from its 16 bytes; none if it was deleted, or if there are no more.
[[nodiscard]] std::optional<NasDosFile> nas_dos_file(std::span<const std::uint8_t, 16> entry);
// Whether a side has a file of this name.
[[nodiscard]] bool nas_dos_has(std::span<const std::uint8_t> track, std::string_view name);

} // namespace vitrine::devices
