// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/apf/apf_disk.h"

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/fm_format.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr int kMostTracks = 40;
constexpr int kGap3 = 33; // what BASIC's INIT leaves between two sectors: 27 bytes and 6 zeroes
constexpr std::uint8_t kUnused = 0xE5;

} // namespace

bool is_apf_disk(std::size_t image_size) {
  const std::size_t tracks = image_size / kApfTrackSize;
  return image_size % kApfTrackSize == 0 && (tracks == kApfDiskTracks || tracks == 35 || tracks == kMostTracks);
}

FluxDisk flux_from_apf_disk(std::span<const std::uint8_t> image) {
  if (!is_apf_disk(image.size())) {
    throw DiskFormatError("Not an APF disk image: it has 34 tracks of eight 256-byte sectors (69632 bytes).");
  }
  const int tracks = static_cast<int>(image.size() / kApfTrackSize);
  FluxDisk disk;
  for (int cylinder = 0; cylinder < tracks; ++cylinder) {
    std::vector<TrackSector> sectors;
    for (int index = 0; index < kApfDiskSectors; ++index) {
      const std::size_t at = static_cast<std::size_t>(cylinder) * kApfTrackSize +
                             static_cast<std::size_t>(index) * kApfSectorSize;
      const auto bytes = image.subspan(at, kApfSectorSize);
      TrackSector sector;
      sector.c = static_cast<std::uint8_t>(cylinder);
      sector.r = static_cast<std::uint8_t>(index + 1);
      sector.n = 1;
      sector.data.assign(bytes.begin(), bytes.end());
      sectors.push_back(std::move(sector));
    }
    disk.set_track(cylinder, 0, fm_format::build_standard_track(sectors, kGap3));
  }
  disk.declare_geometry(tracks, 1);
  return disk;
}

std::vector<std::uint8_t> apf_disk_from_flux(const FluxDisk& disk) {
  const int tracks = std::clamp(disk.cylinders(), kApfDiskTracks, kMostTracks);
  std::vector<std::uint8_t> image(static_cast<std::size_t>(tracks) * kApfTrackSize, kUnused);
  WeakBitRng random;
  for (int cylinder = 0; cylinder < tracks; ++cylinder) {
    const auto track = disk.track(cylinder, 0);
    if (!track) {
      continue;
    }
    for (const DecodedSector& sector : fm_format::decode_sectors(*track, random)) {
      if (!sector.has_data || sector.r < 1 || sector.r > kApfDiskSectors) {
        continue;
      }
      const std::size_t at = static_cast<std::size_t>(cylinder) * kApfTrackSize +
                             static_cast<std::size_t>(sector.r - 1) * kApfSectorSize;
      std::copy_n(sector.data.begin(), std::min(sector.data.size(), kApfSectorSize),
                  image.begin() + static_cast<std::ptrdiff_t>(at));
    }
  }
  return image;
}

} // namespace vitrine::devices
