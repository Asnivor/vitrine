// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/flux_disk.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

inline constexpr int kIqdCylinders = 77;
inline constexpr int kIqdSectors = 26;
inline constexpr int kIqdSectorSize = 128;
inline constexpr std::size_t kIqdSize = std::size_t{kIqdCylinders} * kIqdSectors * kIqdSectorSize;

// The IQ 151's 8-inch disk, its sectors alone. Throws DiskFormatError for another size.
[[nodiscard]] FluxDisk flux_from_iqd(std::span<const std::uint8_t> image);
[[nodiscard]] std::vector<std::uint8_t> iqd_from_flux(const FluxDisk& disk);

} // namespace vitrine::devices
