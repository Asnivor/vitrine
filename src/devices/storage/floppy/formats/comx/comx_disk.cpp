// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/comx/comx_disk.h"

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/fm_format.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr std::size_t kTrackBytes = std::size_t{kComxDiskSectors} * kComxDiskSectorBytes;
constexpr std::size_t kSideBytes = kComxDiskCylinders * kTrackBytes;

// The order the sectors pass the head in, as COMX DOS formats a track.
constexpr std::array<std::uint8_t, kComxDiskSectors> kOrder = {0, 7, 14, 5, 12, 3, 10, 1, 8, 15, 6, 13, 4, 11, 2, 9};
constexpr int kIndexGap = 40;
constexpr int kSectorGap = 10;

std::size_t offset_of(int cylinder, int head, int heads, int sector) {
  const int track = cylinder * heads + head;
  return static_cast<std::size_t>(track) * kTrackBytes + static_cast<std::size_t>(sector) * kComxDiskSectorBytes;
}

} // namespace

bool is_comx_disk_size(std::size_t size) { return size == kSideBytes || size == 2 * kSideBytes; }

FluxDisk flux_from_comx_disk(std::span<const std::uint8_t> image) {
  if (!is_comx_disk_size(image.size())) {
    throw DiskFormatError("A COMX-35 disk image has 71,680 bytes, or 143,360 for two sides.");
  }
  const int heads = image.size() == kSideBytes ? 1 : 2;
  FluxDisk disk;
  for (int cylinder = 0; cylinder < kComxDiskCylinders; ++cylinder) {
    for (int head = 0; head < heads; ++head) {
      std::vector<TrackSector> sectors;
      for (const std::uint8_t number : kOrder) {
        TrackSector sector;
        sector.c = static_cast<std::uint8_t>(cylinder);
        sector.h = static_cast<std::uint8_t>(head);
        sector.r = number;
        sector.n = 0;
        const auto data = image.subspan(offset_of(cylinder, head, heads, number), kComxDiskSectorBytes);
        sector.data.assign(data.begin(), data.end());
        sectors.push_back(std::move(sector));
      }
      disk.set_track(cylinder, head, fm_format::build_standard_track(sectors, kSectorGap, kIndexGap));
    }
  }
  return disk;
}

std::vector<std::uint8_t> comx_disk_from_flux(const FluxDisk& disk) {
  WeakBitRng random;
  const auto sectors_of = [&](int cylinder, int head) {
    const auto track = disk.track(cylinder, head);
    return track ? fm_format::decode_sectors(*track, random) : std::vector<DecodedSector>{};
  };
  // a drive has two heads, so a disk of one side is known by what is on the other
  int heads = 1;
  for (int cylinder = 0; cylinder < kComxDiskCylinders && heads == 1; ++cylinder) {
    heads = sectors_of(cylinder, 1).empty() ? 1 : 2;
  }
  std::vector<std::uint8_t> image(kSideBytes * static_cast<std::size_t>(heads), 0);
  for (int cylinder = 0; cylinder < kComxDiskCylinders; ++cylinder) {
    for (int head = 0; head < heads; ++head) {
      for (const DecodedSector& sector : sectors_of(cylinder, head)) {
        if (sector.r >= kComxDiskSectors || !sector.has_data) {
          continue;
        }
        const std::size_t size = std::min<std::size_t>(kComxDiskSectorBytes, sector.data.size());
        std::copy_n(sector.data.begin(), size,
                    image.begin() + static_cast<std::ptrdiff_t>(offset_of(cylinder, head, heads, sector.r)));
      }
    }
  }
  return image;
}

} // namespace vitrine::devices
