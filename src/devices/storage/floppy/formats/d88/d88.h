// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/formats/disk_formats.h"

namespace vitrine::devices {

inline constexpr DiskGeometry kSharp2D{40, 2, 16, 256, 1, 54};
inline constexpr std::size_t kSharp2DBytes = 40 * 2 * 16 * 256;

bool is_d88(std::span<const std::uint8_t> image);
// The disks in a file that has several, one image after another, as many games of more than one disk are kept. Empty for
// anything else, a single disk included.
std::vector<std::span<const std::uint8_t>> joined_d88(std::span<const std::uint8_t> file);
FluxDisk flux_from_d88(std::span<const std::uint8_t> image);
FluxDisk flux_from_2d(std::span<const std::uint8_t> image);
std::vector<std::uint8_t> d88_from_flux(const FluxDisk& disk);
std::vector<std::uint8_t> sharp_2d_from_flux(const FluxDisk& disk);

} // namespace vitrine::devices
