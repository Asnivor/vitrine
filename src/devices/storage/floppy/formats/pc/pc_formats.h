// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/formats/disk_formats.h"

#include <optional>
#include <string>

namespace vitrine::devices {

// The IBM PC's disks. A plain sector image (IMG, IMA, DSK, 360 and other names) is known by its boot sector's BIOS
// parameter block where it has a sound one, else by its size: from the first DOS's 160K to 2.88 MB.
struct PcDisk {
  FluxDisk disk;
  std::optional<DiskGeometry> geometry; // of a plain sector image
  std::string extension;                // what the disk can be written back as
};

[[nodiscard]] std::optional<DiskGeometry> pc_disk_geometry(std::span<const std::uint8_t> image);
// Any image a PC's drive takes: those above, IMD, HxC's MFM, and everything load_disk_image() knows.
[[nodiscard]] PcDisk load_pc_disk(std::span<const std::uint8_t> image);
[[nodiscard]] FluxDisk flux_from_pc_sectors(std::span<const std::uint8_t> image, const DiskGeometry& geometry);
[[nodiscard]] std::vector<std::uint8_t> pc_sectors_from_flux(const FluxDisk& disk, const DiskGeometry& geometry);

// ImageDisk (.imd), Dave Dunfield's: each track's mode, its sectors' numbers and their data as they were read, with
// deleted marks and errors.
[[nodiscard]] bool is_imd(std::span<const std::uint8_t> image);
[[nodiscard]] FluxDisk flux_from_imd(std::span<const std::uint8_t> image);

// HxC's MFM (.mfm): each track's raw cells, clocks and all, which is how MAME keeps copy-protected disks.
[[nodiscard]] bool is_hxc_mfm(std::span<const std::uint8_t> image);
[[nodiscard]] FluxDisk flux_from_hxc_mfm(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
