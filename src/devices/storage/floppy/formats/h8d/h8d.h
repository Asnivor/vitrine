// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/hard_sector_disk.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// H8D: a disk of Heath's H-17 drives, ten hard sectors of 256 bytes to a track. The image is the sectors' data alone,
// track by track with the sides together; the headers are made again from it.

inline constexpr int kH8dSectors = 10;
inline constexpr std::size_t kH8dSectorSize = 256;

// Whether it is one of the sizes the drives came in: 40 or 80 tracks, on one side or both.
[[nodiscard]] bool is_h8d_size(std::size_t size);
// Whether an image begins as Heath's own system, HDOS, writes it. `start` is its first 4K or more.
[[nodiscard]] bool is_hdos_disk(std::span<const std::uint8_t> start);

// Throws DiskFormatError.
[[nodiscard]] HardSectorDisk read_h8d(std::span<const std::uint8_t> image);
// The sectors of a disk, those that can't be read as zeroes.
[[nodiscard]] std::vector<std::uint8_t> write_h8d(const HardSectorDisk& disk);

// The drive's check over the bytes after a sync character.
[[nodiscard]] std::uint8_t h17_check(std::span<const std::uint8_t> bytes);

} // namespace vitrine::devices
