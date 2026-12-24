// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Amiga's own track layout, which no PC-style controller reads: eleven sectors of 512 bytes (22 on a high density
// disk) that follow each other without gaps, each a pair of syncs, its number, a label and two checksums before its data,
// and every long word split into its odd bits and then its even ones. From the Amiga Hardware Reference Manual, appendix
// "Amiga floppy disk format", and trackdisk.device's documentation.

#pragma once

#include "devices/storage/floppy/media/flux_disk.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::devices::amiga_format {

inline constexpr int kSectorBytes = 512;
inline constexpr int kHeaderCells = 32 + 32 + 64 + 256 + 64 + 64; // two blank bytes, the syncs, number, label, checksums
inline constexpr int kSectorCells = kHeaderCells + kSectorBytes * 16;

// Every sector on the track once, in the order they pass the head: cylinder, side and number (from 0) as its header says.
// Weak cells are read as stored.
[[nodiscard]] std::vector<SectorLocation> decode_sector_locations(const MfmTrack& track);

// A track as AmigaDOS formats it, with its sectors' data one after another (11 or 22 of them).
[[nodiscard]] std::shared_ptr<const MfmTrack> build_track(int cylinder, int side, std::span<const std::uint8_t> data);

// A plain image (ADF): 80 cylinders of two sides. Throws DiskFormatError for another size.
[[nodiscard]] FluxDisk disk_from_adf(std::span<const std::uint8_t> image);

} // namespace vitrine::devices::amiga_format
