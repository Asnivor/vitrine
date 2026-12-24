// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/fm11/fm11_raw.h"

#include "devices/storage/floppy/formats/disk_formats.h"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr int kCylinders = 77;
constexpr int kSides = 2;
constexpr int kSectors = 26;
constexpr std::size_t kSectorBytes = 256;
constexpr std::size_t kShortSectorBytes = 128;
constexpr std::size_t kEvenBytes = kCylinders * kSides * kSectors * kSectorBytes;
constexpr std::size_t kPackedBytes = kEvenBytes - kSectors * (kSectorBytes - kShortSectorBytes);

} // namespace

bool is_fm11_raw(std::span<const std::uint8_t> image) {
  return image.size() == kPackedBytes || image.size() == kEvenBytes;
}

FluxDisk flux_from_fm11_raw(std::span<const std::uint8_t> image) {
  if (!is_fm11_raw(image)) {
    throw DiskFormatError("An FM-11 2HD disk image has 1,021,696 or 1,025,024 bytes.");
  }
  const bool packed = image.size() == kPackedBytes;
  FluxDisk disk;
  disk.declare_geometry(kCylinders, kSides);
  std::size_t place = 0;
  for (int cylinder = 0; cylinder < kCylinders; ++cylinder) {
    for (int side = 0; side < kSides; ++side) {
      const bool single_density = cylinder == 0 && side == 0;
      const std::size_t size = single_density ? kShortSectorBytes : kSectorBytes;
      std::vector<TrackSector> sectors;
      for (int number = 1; number <= kSectors; ++number) {
        TrackSector& sector = sectors.emplace_back();
        sector.c = static_cast<std::uint8_t>(cylinder);
        sector.h = static_cast<std::uint8_t>(side);
        sector.r = static_cast<std::uint8_t>(number);
        sector.n = single_density ? 0 : 1;
        const auto data = image.subspan(place, size);
        sector.data.assign(data.begin(), data.end());
        place += packed ? size : kSectorBytes;
      }
      disk.set_track(cylinder, side, build_fitting_track(sectors, single_density, true));
    }
  }
  return disk;
}

bool is_high_density(const FluxDisk& disk) {
  constexpr int kBetween = 125'000; // cells: 100,000 pass in a turn at 250 kbit/s, and 166,667 or more at 500
  for (int cylinder = 0; cylinder < disk.cylinders(); ++cylinder) {
    for (int side = 0; side < disk.sides(); ++side) {
      const auto track = disk.track(cylinder, side);
      if (track && track->cell_count() > kBetween) {
        return true;
      }
    }
  }
  return false;
}

} // namespace vitrine::devices
