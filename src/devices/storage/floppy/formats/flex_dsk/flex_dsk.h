// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/flux_disk.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::devices {

// The disks of FLEX, the 6809's operating system, and of the Polycorp Poly's POLYSYS, which is made from it, as plain
// sectors in order: FM, or MFM with eighteen sectors a side, 256 bytes a sector, the second side's numbers going on
// from the first's. FLEX's third sector says how many tracks and sectors there are. With them go the Poly's CP/M disks,
// of eight 512-byte sectors a side.
struct FlexGeometry {
  int cylinders = 0;
  int sides = 0;
  int sectors = 0; // a side
  int sector_size = 256;
  bool double_density = false;

  [[nodiscard]] bool eight_inch() const { return !double_density && (cylinders > 45 || sectors > 10); }
};

[[nodiscard]] std::optional<FlexGeometry> flex_geometry(std::span<const std::uint8_t> image);
[[nodiscard]] bool is_flex_disk(std::span<const std::uint8_t> image);
// Throws DiskFormatError.
[[nodiscard]] FluxDisk flux_from_flex(std::span<const std::uint8_t> image);
// The disk as an image again, or nothing if it has no such format; a sector that can't be read is zeros.
[[nodiscard]] std::vector<std::uint8_t> flex_from_flux(const FluxDisk& disk);

} // namespace vitrine::devices
