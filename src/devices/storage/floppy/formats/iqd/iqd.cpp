// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/iqd/iqd.h"

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/fm_format.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

// Gaps that make a revolution 5208 bytes of 32 us: 26 sectors of 161 bytes with their marks and syncs, gap 3 after
// each, and gap 1. (IBM's gap 3 is 27 bytes, with the rest in one gap before the index hole.)
constexpr int kGap3 = 38;
constexpr int kGap1 = 34;

} // namespace

FluxDisk flux_from_iqd(std::span<const std::uint8_t> image) {
  if (image.size() != kIqdSize) {
    throw DiskFormatError("Not an IQ 151 disk (.iqd): it must be 256,256 bytes long");
  }
  FluxDisk disk;
  for (int cylinder = 0; cylinder < kIqdCylinders; ++cylinder) {
    std::vector<TrackSector> sectors;
    for (int index = 0; index < kIqdSectors; ++index) {
      const auto start = static_cast<std::size_t>(cylinder * kIqdSectors + index) * kIqdSectorSize;
      const auto bytes = image.subspan(start, kIqdSectorSize);
      TrackSector sector;
      sector.c = static_cast<std::uint8_t>(cylinder);
      sector.r = static_cast<std::uint8_t>(index + 1);
      sector.data.assign(bytes.begin(), bytes.end());
      sectors.push_back(std::move(sector));
    }
    disk.set_track(cylinder, 0, fm_format::build_standard_track(sectors, kGap3, kGap1));
  }
  return disk;
}

std::vector<std::uint8_t> iqd_from_flux(const FluxDisk& disk) {
  std::vector<std::uint8_t> image(kIqdSize, 0);
  WeakBitRng rng;
  for (int cylinder = 0; cylinder < std::min(disk.cylinders(), kIqdCylinders); ++cylinder) {
    const auto track = disk.track(cylinder, 0);
    if (!track) {
      continue;
    }
    for (const DecodedSector& sector : fm_format::decode_sectors(*track, rng)) {
      if (sector.r < 1 || sector.r > kIqdSectors || !sector.has_data || sector.data.size() != kIqdSectorSize) {
        continue;
      }
      const auto start = static_cast<std::ptrdiff_t>(cylinder * kIqdSectors + sector.r - 1) * kIqdSectorSize;
      std::copy(sector.data.begin(), sector.data.end(), image.begin() + start);
    }
  }
  return image;
}

} // namespace vitrine::devices
