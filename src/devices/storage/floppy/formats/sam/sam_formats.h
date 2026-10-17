// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/flux_disk.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// SAM Coupé disk images (beside .mgt, which the MGT formats handle, and EDSK, which the DSK reader
// does). See docs/samcoupe.md.
//
// SAD (Aley Keprt's SAm Disk): a 22-byte header ("Aley's disk backup", heads, cylinders, sectors,
// sector size / 64), then the sectors side by side: all of side 0's cylinders, then side 1's. A
// version 2 file is the same, gzipped.
[[nodiscard]] bool is_sad(std::span<const std::uint8_t> d);
[[nodiscard]] FluxDisk flux_from_sad(std::span<const std::uint8_t> d);

// SDF (SimCoupe's interim SAM Disk File, before EDSK): 80-83 cylinders x 2 sides of 6144-byte
// tracks, cylinder by cylinder; each track a sector count, then per sector an 8-byte record (ID
// status, data status, C, H, R, N, the ID's CRC) and its data. Known only by its size.
[[nodiscard]] bool is_sdf_size(std::span<const std::uint8_t> d);
[[nodiscard]] FluxDisk flux_from_sdf(std::span<const std::uint8_t> d);

// SBT (Andrew Collier's SAM BooTable file): code that runs at &8000, put on an MGT disk as SAMdisk
// does: one CODE file, "autoExec", from track 4 sector 1 (the sector the ROM boots from), so a file
// marked BOOT at offset &F7 boots by itself. Known by its .sbt name; at most 795,591 bytes.
[[nodiscard]] FluxDisk flux_from_sbt(std::span<const std::uint8_t> file);

// A SAM disk image of any format the SAM's drives take, by its content (and an .sbt file by its name):
// SAD, SDF, a headerless MGT image (.mgt, or TOSEC's .dsk), SBT, else anything load_disk_image knows
// (EDSK, TD0...), a raw image read as MGT. True from is_sam_disk when the image needs this rather than
// load_disk_image (SAD, SDF, MGT, SBT).
[[nodiscard]] bool is_sam_disk(std::span<const std::uint8_t> d, std::string_view name);
[[nodiscard]] FluxDisk load_sam_disk(std::span<const std::uint8_t> d, std::string_view name);

// A gzip file's contents (one member, any size), or empty if it isn't gzip or doesn't inflate.
[[nodiscard]] std::vector<std::uint8_t> gunzip(std::span<const std::uint8_t> d);

} // namespace vitrine::devices
