// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/flux_disk.h"

#include <cstdint>
#include <span>

namespace vitrine::devices {

// The Fujitsu FM-11's 2HD disks as files with nothing but the sectors: 77 cylinders of two sides with 26 sectors a
// side, of 256 bytes in MFM, except the first cylinder's first side, which is in FM with 128 bytes (as on IBM's 8-inch
// disks). Such a file has 1,021,696 bytes, or 1,025,024 if it gives the short sectors 256 bytes too.
[[nodiscard]] bool is_fm11_raw(std::span<const std::uint8_t> image);
// Throws DiskFormatError if it isn't one.
[[nodiscard]] FluxDisk flux_from_fm11_raw(std::span<const std::uint8_t> image);
// Whether a disk is recorded at the 2HD drives' 500 kbit/s: by its longest track.
[[nodiscard]] bool is_high_density(const FluxDisk& disk);

} // namespace vitrine::devices
