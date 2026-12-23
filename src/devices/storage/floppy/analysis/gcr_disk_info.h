// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/gcr_disk.h"
#include "emu/services.h"

#include <cstdint>
#include <string>
#include <vector>

namespace vitrine::devices {

// A block as it lies on a GCR track: its header, and the data after it.
struct GcrBlock {
  int header_track = 0, sector = 0;
  std::uint8_t id1 = 0, id2 = 0;
  bool header_ok = true;
  bool has_data = false;
  bool data_ok = true;
  std::uint32_t start = 0; // the first bit of its header, after the sync; its place on the track
  std::uint32_t end = 0;   // the bit after its data, or after its header if it has none
};
// The blocks on a track, in the order they pass the head.
[[nodiscard]] std::vector<GcrBlock> gcr_track_blocks(const GcrDisk::Track& track);

// What a Commodore GCR disk (a D64 or G64, as the 1541 sees it) holds, read off its tracks as the drive's DOS
// would, for the disk information panel: each track's sectors from their headers and data blocks (the
// checksums checked), CBM DOS's BAM and directory, and what looks like protection (half-tracks with data,
// tracks past 35, a track with too few or too many sectors, or bad checksums). Read-only.
//
// In the report a sector's C is the track its header names, R its number and N 1 (256 bytes); a track's
// cylinder is the track number less one. A half-track with data is listed as a track of its own, its
// cylinder the track it follows.
[[nodiscard]] emu::DiskInfo::Report gcr_disk_report(const GcrDisk& disk, std::string name);

} // namespace vitrine::devices
