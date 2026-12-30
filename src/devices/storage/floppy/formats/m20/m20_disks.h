// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/lib/formats/m20_dsk.cpp (BSD-3-Clause, copyright-holders Olivier Galibert)

#pragma once

#include "devices/storage/floppy/formats/disk_formats.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// The Olivetti M20's disks: 35 cylinders, two sides, 16 sectors a track numbered from 1. The first track is single
// density with 128 bytes a sector, the others double density with 256. A plain image gives every sector 256 bytes, the
// first track's too, of which only the first half counts.
inline constexpr std::size_t kM20ImageSize = 35 * 2 * 16 * 256;

// The first sector, which says what the disk is, as PCOS writes it on every disk it formats.
inline constexpr std::size_t kM20LabelSize = 128;
[[nodiscard]] const std::array<std::uint8_t, kM20LabelSize>& m20_volume_label();
// The image is of a PCOS disk: its label says so, or its first track is empty and the next is a PCOS disk's.
[[nodiscard]] bool is_m20_image(std::span<const std::uint8_t> image);

// The image is the size of an MS-DOS disk that the 8086 card can start: 8 or 9 sectors of 512 bytes to a track.
[[nodiscard]] bool is_m20_dos_image(std::span<const std::uint8_t> image);

[[nodiscard]] FluxDisk flux_from_m20_sectors(std::span<const std::uint8_t> image);
// nullopt if the disk has more than an image holds.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> m20_sectors_from_flux(const FluxDisk& disk);

// Any disk image that the M20 can read: its own, MS-DOS's with 8 or 9 sectors of 512 bytes, or one that describes its
// tracks (IMD, Teledisk, HFE...). Many dumps of PCOS disks lack the first track, which PC controllers can't read: their
// images have zeros there, and get the usual label back. Throws DiskFormatError.
[[nodiscard]] FluxDisk load_m20_disk(std::span<const std::uint8_t> image);
// The disk as it is now, as a plain image if one holds it, else as an HFE file.
[[nodiscard]] WrittenDisk write_m20_disk(const FluxDisk& disk, std::string_view name);

} // namespace vitrine::devices
