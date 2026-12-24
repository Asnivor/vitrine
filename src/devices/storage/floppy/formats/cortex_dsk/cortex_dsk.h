// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/flux_disk.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::devices {

// The Powertran Cortex's disk images: every sector in order, each cylinder's sides in turn, then sixteen bytes that say
// what disk it was ("CORTEX DISK", a zero, the tracks, the sides, the density, and one that isn't used). There are 16
// sectors a track, of 128 bytes in FM or 256 in MFM. The MFM disks aren't IBM's: an ID or a data field has only the three
// A1 marks before it.
struct CortexGeometry {
  int cylinders = 0;
  int sides = 0;
  bool double_density = false;

  [[nodiscard]] int sector_size() const { return double_density ? 256 : 128; }
};

// From the last bytes, or, for an image without them, its size.
[[nodiscard]] std::optional<CortexGeometry> cortex_geometry(std::span<const std::uint8_t> image);
[[nodiscard]] bool has_cortex_trailer(std::span<const std::uint8_t> image);
// Throws DiskFormatError.
[[nodiscard]] FluxDisk flux_from_cortex(std::span<const std::uint8_t> image);
// A disk's own, from its tracks: a program may have formatted it anew.
[[nodiscard]] CortexGeometry cortex_geometry(const FluxDisk& disk);
// The disk as an image again; a sector that isn't there or can't be read is zeros.
[[nodiscard]] std::vector<std::uint8_t> cortex_from_flux(const FluxDisk& disk);

} // namespace vitrine::devices
