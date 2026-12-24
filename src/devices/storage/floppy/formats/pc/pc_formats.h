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
// An FLP: "PCM", two zeros, then the sides, tracks, sectors and bytes in each (words), and the sectors. TOSEC's disks
// for the RM Nimbus have it.
[[nodiscard]] bool is_pcm_flp(std::span<const std::uint8_t> start, std::uint64_t size);
inline constexpr std::size_t kPcmFlpHeader = 13;

// Any image a PC's drive takes: those above, FLP, IMD, HxC's MFM, Apridisk, and everything load_disk_image() knows.
[[nodiscard]] PcDisk load_pc_disk(std::span<const std::uint8_t> image);
[[nodiscard]] FluxDisk flux_from_pc_sectors(std::span<const std::uint8_t> image, const DiskGeometry& geometry);
[[nodiscard]] std::vector<std::uint8_t> pc_sectors_from_flux(const FluxDisk& disk, const DiskGeometry& geometry);

} // namespace vitrine::devices
