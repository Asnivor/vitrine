// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/hard_sector_disk.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// DSK: a disk of the MITS 88-DCDD's 8-inch drives, 77 tracks of 32 hard sectors with their 137 bytes as the computer
// reads them. Some images have 96 bytes more at the end.
[[nodiscard]] bool is_mits_disk_size(std::size_t size);
// Whether its first two tracks are numbered as MITS' software numbers them. `start` is the image's first 5K or more.
[[nodiscard]] bool is_mits_disk(std::span<const std::uint8_t> start);

// Throws DiskFormatError.
[[nodiscard]] HardSectorDisk read_mits_dsk(std::span<const std::uint8_t> image);
[[nodiscard]] std::vector<std::uint8_t> write_mits_dsk(const HardSectorDisk& disk);

} // namespace vitrine::devices
