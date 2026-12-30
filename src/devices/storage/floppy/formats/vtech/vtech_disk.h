// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/lib/formats/vt_dsk.cpp (BSD-3-Clause, copyright-holder Olivier Galibert)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.

#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// The VTech Laser's and VZ's `.dsk` (and `.dvz`): the bytes of each sector as VZ DOS writes them, its marks and number
// before it. 40 tracks of 16 sectors of 128 bytes, in the DOS's own order.
inline constexpr int kVtechTracks = 40;
inline constexpr int kVtechSectors = 16;
inline constexpr int kVtechSectorBytes = 128;

struct VtechSector {
  int track = 0, sector = 0;
  std::span<const std::uint8_t> data; // in the image
};
[[nodiscard]] bool is_vtech_disk(std::span<const std::uint8_t> image); // it starts with a sector's mark
[[nodiscard]] std::vector<VtechSector> read_vtech_disk(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
