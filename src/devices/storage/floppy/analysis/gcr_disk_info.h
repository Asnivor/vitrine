// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/gcr_disk.h"
#include "emu/services.h"

#include <string>

namespace vitrine::devices {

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
