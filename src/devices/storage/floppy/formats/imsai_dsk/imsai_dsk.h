// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/hard_sector_disk.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// DSK: an 8-inch disk of IBM's first format as the IMSAI's disk interface has them, 77 tracks of 26 sectors of 128
// bytes. The image is the data alone, in the sectors' numbers' order.
inline constexpr std::size_t kImsaiDiskSize = std::size_t{77} * 26 * 128;

// Throws DiskFormatError.
[[nodiscard]] HardSectorDisk read_imsai_dsk(std::span<const std::uint8_t> image);
[[nodiscard]] std::vector<std::uint8_t> write_imsai_dsk(const HardSectorDisk& disk);

} // namespace vitrine::devices
