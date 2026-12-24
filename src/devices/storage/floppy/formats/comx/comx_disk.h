// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/flux_disk.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// The COMX-35's disks as raw .img files: 35 tracks of sixteen 128-byte sectors in single density, numbered from 0, on
// one side (71,680 bytes) or two (143,360, the sides of each cylinder together).
inline constexpr int kComxDiskCylinders = 35;
inline constexpr int kComxDiskSectors = 16;
inline constexpr int kComxDiskSectorBytes = 128;

[[nodiscard]] bool is_comx_disk_size(std::size_t size);
// Throws DiskFormatError for any other size.
[[nodiscard]] FluxDisk flux_from_comx_disk(std::span<const std::uint8_t> image);
// The disk as an image again, of one side or two as it has them; a sector that can't be read is zeros.
[[nodiscard]] std::vector<std::uint8_t> comx_disk_from_flux(const FluxDisk& disk);

} // namespace vitrine::devices
