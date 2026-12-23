// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/formats/disk_formats.h"

namespace vitrine::devices {

// Dave Dunfield's ImageDisk (.imd): a comment, then each track's sectors in the order they pass the head.
struct ImdTrack {
  int cylinder = 0, side = 0;
  bool fm = false;           // single density
  bool high_density = false; // 500 kbit/s
  std::vector<TrackSector> sectors;
};

[[nodiscard]] bool is_imd(std::span<const std::uint8_t> d);
[[nodiscard]] std::vector<ImdTrack> parse_imd(std::span<const std::uint8_t> d);
[[nodiscard]] FluxDisk flux_from_imd(std::span<const std::uint8_t> d);
// A disk as an ImageDisk file. A track with sectors of both densities has a record for each, which few programs read.
[[nodiscard]] std::vector<std::uint8_t> imd_from_flux(const FluxDisk& disk);

} // namespace vitrine::devices
