// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/formats/disk_formats.h"

namespace vitrine::devices {

// The X68000's 1.2 MB disk: 77 cylinders, two sides, eight sectors of 1,024 bytes, 500 kbit/s at 360 rpm. The headerless
// image of one is called XDF, HDM or 2HD.
inline constexpr DiskGeometry kX68000Disk{77, 2, 8, 1024, 1, 116};
inline constexpr std::size_t kX68000DiskBytes = 77 * 2 * 8 * 1024;

// DIM: DIFC.X's image, a 256-byte header and then the tracks it says it holds.
[[nodiscard]] bool is_dim(std::span<const std::uint8_t> image);
[[nodiscard]] FluxDisk flux_from_dim(std::span<const std::uint8_t> image);
// The disk in the layout `original` had, whose header is kept.
[[nodiscard]] std::vector<std::uint8_t> dim_from_flux(const FluxDisk& disk, std::span<const std::uint8_t> original);

[[nodiscard]] FluxDisk flux_from_xdf(std::span<const std::uint8_t> image);
[[nodiscard]] std::vector<std::uint8_t> xdf_from_flux(const FluxDisk& disk);

// A revolution at 500 kbit/s and 360 rpm: 166,667 cells of 1 us, in whole bytes.
inline constexpr int k2HdRevolutionCells = 166'656;

// The disk with every short track's last gap drawn out to a revolution of that many cells, for images (D88) whose tracks
// are built without regard to their length.
[[nodiscard]] FluxDisk with_full_tracks(const FluxDisk& disk, int revolution_cells);
[[nodiscard]] FluxDisk with_full_2hd_tracks(const FluxDisk& disk);

} // namespace vitrine::devices
