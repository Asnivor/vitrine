// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/flux_disk.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// The APF Imagination Machine's disk (README.md): 34 tracks on one side, each of eight sectors of 256 bytes numbered
// from 1, in single density. An image is the sectors in order; one of 35 or 40 whole tracks is taken too.
inline constexpr int kApfDiskTracks = 34;
inline constexpr int kApfDiskSectors = 8;
inline constexpr std::size_t kApfSectorSize = 256;
inline constexpr std::size_t kApfTrackSize = kApfDiskSectors * kApfSectorSize;

[[nodiscard]] bool is_apf_disk(std::size_t image_size);
// Throws DiskFormatError for another size.
[[nodiscard]] FluxDisk flux_from_apf_disk(std::span<const std::uint8_t> image);
// The sectors as they are on the disk now; those that can't be read are left as an unused disk's.
[[nodiscard]] std::vector<std::uint8_t> apf_disk_from_flux(const FluxDisk& disk);

} // namespace vitrine::devices
