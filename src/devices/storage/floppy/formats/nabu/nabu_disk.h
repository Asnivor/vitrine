// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Brian Johnson
// Derived from: MAME @ db241df3f0
//               src/lib/formats/nabupc_dsk.cpp (the three formats, their gaps and the bytes before track 0)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/flux_disk.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// The NABU PC's disk images: sectors of 1024 bytes in order, five to a track, each cylinder's sides in turn. There are
// three sizes: 40 cylinders with one side or two, and 80 with two. The disks themselves say which they are in the gap
// after track 0's index, where CP/M looks with a Read Track: two A1 marks and then CP/M's own disk parameters.
inline constexpr std::size_t kNabuTrackSize = 5 * 1024;

[[nodiscard]] bool is_nabu_disk_size(std::uint64_t size);
// Throws DiskFormatError.
[[nodiscard]] FluxDisk flux_from_nabu(std::span<const std::uint8_t> image);
// The disk as an image again; a sector that can't be read is zeros.
[[nodiscard]] std::vector<std::uint8_t> nabu_from_flux(const FluxDisk& disk);

} // namespace vitrine::devices
