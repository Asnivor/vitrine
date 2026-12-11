// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/flux_disk.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// The Oric's disk images (docs/oric.md, "Media"), all named .dsk:
//
// - MFM_DISK (Fabrice Frances's, Euphoric's and Oricutron's): a 256-byte header ("MFM_DISK", then the sides,
//   the tracks and the geometry as 32-bit little-endian words), then each track's 6,250 bytes as the FDC reads
//   them (in a 6,400-byte slot), every track of side 0 and then side 1's. A1 A1 A1 is a sync with the missing
//   clock, C2 C2 C2 the index mark's. What any FDC can write (Sedoric's copy protections, odd sectors) goes in.
// - ORICDISK (the older one): a 256-byte header ("ORICDISK", then the sides, the tracks and the sectors a
//   track, 32-bit little-endian), then 256-byte sectors numbered from 1, side by side as MFM_DISK.
// - The Jasmin's own images: 41 tracks of 17 256-byte sectors, one side or two, no header (MAME's layout: the
//   sectors of side 0's tracks, then side 1's, and laid down interleaved).
[[nodiscard]] bool is_oric_mfm_disk(std::span<const std::uint8_t> d);
[[nodiscard]] FluxDisk flux_from_oric_mfm_disk(std::span<const std::uint8_t> d);
[[nodiscard]] bool is_oric_old_disk(std::span<const std::uint8_t> d);
[[nodiscard]] FluxDisk flux_from_oric_old_disk(std::span<const std::uint8_t> d);
[[nodiscard]] bool is_oric_jasmin_raw(std::span<const std::uint8_t> d);
[[nodiscard]] FluxDisk flux_from_oric_jasmin_raw(std::span<const std::uint8_t> d);

// Any of the three; nothing else is an Oric disk.
[[nodiscard]] bool is_oric_disk(std::span<const std::uint8_t> d);
[[nodiscard]] FluxDisk load_oric_disk(std::span<const std::uint8_t> d);

// The disk as an MFM_DISK again, each track read back as bytes from its first cell, realigned at each sync
// (what the machine wrote included).
[[nodiscard]] std::vector<std::uint8_t> oric_mfm_disk_from_flux(const FluxDisk& disk);

} // namespace vitrine::devices
