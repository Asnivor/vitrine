// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/lib/formats/m20_dsk.cpp (BSD-3-Clause, copyright-holders Olivier Galibert)

#include "devices/storage/floppy/formats/m20/m20_disks.h"

#include "devices/storage/floppy/media/fm_format.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr int kCylinders = 35;
constexpr int kSides = 2;
constexpr int kSectors = 16;
constexpr std::size_t kSlot = 256; // a sector's place in the image
constexpr std::size_t kTrackBytes = kSectors * kSlot;
constexpr std::size_t kFirstSectorBytes = 128;

constexpr std::size_t kMagicAt = 0x2C;
constexpr std::string_view kMagic = "PCOS";

struct DosSize {
  std::size_t bytes;
  int cylinders;
  int sides;
  int sectors;
};
constexpr std::array<DosSize, 4> kDosSizes = {{
    {163'840, 40, 1, 8},
    {184'320, 40, 1, 9},
    {327'680, 40, 2, 8},
    {368'640, 40, 2, 9},
}};

constexpr bool is_first_track(int cylinder, int side) { return cylinder == 0 && side == 0; }

// The sectors pass the head as 9, 1, 10, 2 and so on.
constexpr int sector_at(int position) { return position / 2 + (position % 2 == 0 ? 8 : 0); }

std::size_t slot_offset(int cylinder, int side, int sector) {
  return static_cast<std::size_t>(cylinder * kSides + side) * kTrackBytes + static_cast<std::size_t>(sector) * kSlot;
}

std::span<const std::uint8_t> first_track(std::span<const std::uint8_t> image) { return image.first(kTrackBytes); }

bool is_empty(std::span<const std::uint8_t> bytes) {
  return std::ranges::all_of(bytes, [](std::uint8_t byte) { return byte == 0; });
}

std::string extension_of(std::string_view name) {
  const auto dot = name.find_last_of('.');
  std::string extension(dot == std::string_view::npos ? std::string_view{} : name.substr(dot + 1));
  std::ranges::transform(extension, extension.begin(),
                         [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return extension;
}

} // namespace

const std::array<std::uint8_t, kM20LabelSize>& m20_volume_label() {
  // 35 (0x23) cylinders, 2 sides, 16 (0x10) sectors and 0x100 bytes a sector. The last block is a list of bad sectors
  // that has none. The rest is the same on every disk that has a label.
  static const auto kLabel = [] {
    constexpr std::array<std::uint8_t, 0x34> kStart = {
        0x01, 0x04, 0x00, 0x23, 0x02, 0x10, 0x01, 0x00, 0x00, 0x0A, 0x00, 0xC4, 0x00, 0x86, 0x1E, 0x00, 0xFF, 0xFF,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x22, 0x00, 0x00, 0x00, 0x22, 0xFF, 0xFF, 0xFF, 0xFF,
        0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 'P',  'C',  'O',  'S',  0x00, 0x00, 0x00, 0x02};
    constexpr std::size_t kList = 0x48;
    constexpr std::array<std::uint8_t, 6> kListStart = {0x00, 0x01, 0xFF, 0xFF, 0x01, 0x01};
    std::array<std::uint8_t, kM20LabelSize> label{};
    std::ranges::copy(kStart, label.begin());
    std::fill(label.begin() + kList, label.end(), std::uint8_t{0xFF});
    std::ranges::copy(kListStart, label.begin() + kList);
    return label;
  }();
  return kLabel;
}

bool is_m20_image(std::span<const std::uint8_t> image) {
  if (image.size() != kM20ImageSize) {
    return false;
  }
  if (std::ranges::equal(image.subspan(kMagicAt, kMagic.size()), kMagic,
                         [](std::uint8_t byte, char c) { return byte == static_cast<std::uint8_t>(c); })) {
    return true;
  }
  // The second track starts with the header of the system's file: its size, how many runs of sectors it has, and the
  // first run's start, which is the sector after the header's.
  const auto second = image.subspan(kTrackBytes, kSlot);
  constexpr std::size_t kZerosEnd = 0x16;
  constexpr std::size_t kRunStart = 0x1A;
  return is_empty(first_track(image)) && second[4] == 0 && (second[5] == 1 || second[5] == 2) &&
         is_empty(second.subspan(6, kZerosEnd - 6)) && second[kRunStart] == 0 && second[kRunStart + 1] == 0x11;
}

bool is_m20_dos_image(std::span<const std::uint8_t> image) {
  return std::ranges::any_of(kDosSizes, [&](const DosSize& size) { return size.bytes == image.size(); });
}

FluxDisk flux_from_m20_sectors(std::span<const std::uint8_t> image) {
  if (image.size() != kM20ImageSize) {
    throw DiskFormatError("this isn't an M20 disk image: one has 286,720 bytes");
  }
  FluxDisk disk;
  for (int cylinder = 0; cylinder < kCylinders; ++cylinder) {
    for (int side = 0; side < kSides; ++side) {
      const bool single_density = is_first_track(cylinder, side);
      const std::size_t bytes = single_density ? kFirstSectorBytes : kSlot;
      std::vector<TrackSector> sectors;
      for (int position = 0; position < kSectors; ++position) {
        const int number = sector_at(position);
        const auto data = image.subspan(slot_offset(cylinder, side, number), bytes);
        TrackSector sector;
        sector.c = static_cast<std::uint8_t>(cylinder);
        sector.h = static_cast<std::uint8_t>(side);
        sector.r = static_cast<std::uint8_t>(number + 1);
        sector.n = single_density ? 0 : 1;
        sector.data.assign(data.begin(), data.end());
        sectors.push_back(std::move(sector));
      }
      disk.set_track(cylinder, side, build_fitting_track(sectors, single_density));
    }
  }
  return disk;
}

std::optional<std::vector<std::uint8_t>> m20_sectors_from_flux(const FluxDisk& disk) {
  std::vector<std::uint8_t> image(kM20ImageSize);
  WeakBitRng rng(1);
  for (int cylinder = 0; cylinder < kCylinders; ++cylinder) {
    for (int side = 0; side < kSides; ++side) {
      const auto track = disk.track(cylinder, side);
      if (track == nullptr) {
        continue;
      }
      const bool single_density = is_first_track(cylinder, side);
      const std::size_t bytes = single_density ? kFirstSectorBytes : kSlot;
      const auto sectors =
          single_density ? fm_format::decode_sectors(*track, rng) : mfm_format::decode_sectors(*track, rng);
      for (const auto& sector : sectors) {
        if (sector.r >= 1 && sector.r <= kSectors && sector.data.size() == bytes) {
          std::ranges::copy(sector.data, image.begin() + static_cast<std::ptrdiff_t>(
                                                             slot_offset(cylinder, side, sector.r - 1)));
        }
      }
    }
  }
  if (!holds_the_disk(flux_from_m20_sectors(image), disk)) {
    return std::nullopt;
  }
  return image;
}

FluxDisk load_m20_disk(std::span<const std::uint8_t> image) {
  if (is_known_disk_image(image)) {
    return load_disk_image(image);
  }
  if (image.size() == kM20ImageSize) {
    if (is_m20_image(image) && is_empty(first_track(image))) {
      std::vector<std::uint8_t> labelled(image.begin(), image.end());
      std::ranges::copy(m20_volume_label(), labelled.begin());
      return flux_from_m20_sectors(labelled);
    }
    return flux_from_m20_sectors(image);
  }
  for (const auto& size : kDosSizes) {
    if (image.size() == size.bytes) {
      constexpr int kGap3 = 80;
      const DiskGeometry geometry{size.cylinders, size.sides, size.sectors, 512, 1, kGap3};
      return flux_from_raw_sectors(image, geometry);
    }
  }
  throw DiskFormatError("the M20 doesn't know a disk image of " + std::to_string(image.size()) + " bytes");
}

WrittenDisk write_m20_disk(const FluxDisk& disk, std::string_view name) {
  const auto extension = extension_of(name);
  const bool plain = extension == "img" || extension == "dsk";
  const std::string kept = plain ? extension : std::string("img");
  const std::string note = plain ? "" : "saved as a plain image of its sectors";
  if (auto image = m20_sectors_from_flux(disk)) {
    return {std::move(*image), kept, !plain, note};
  }
  WeakBitRng rng(1);
  for (const auto& size : kDosSizes) {
    std::vector<std::uint8_t> image(size.bytes);
    const std::size_t track_bytes = static_cast<std::size_t>(size.sectors) * 512;
    for (int track_number = 0; track_number < size.cylinders * size.sides; ++track_number) {
      const auto track = disk.track(track_number / size.sides, track_number % size.sides);
      if (track == nullptr) {
        continue;
      }
      for (const auto& sector : mfm_format::decode_sectors(*track, rng)) {
        if (sector.r >= 1 && sector.r <= size.sectors && sector.data.size() == 512) {
          const auto offset =
              static_cast<std::size_t>(track_number) * track_bytes + static_cast<std::size_t>(sector.r - 1) * 512;
          std::ranges::copy(sector.data, image.begin() + static_cast<std::ptrdiff_t>(offset));
        }
      }
    }
    if (holds_the_disk(load_m20_disk(image), disk)) {
      return {std::move(image), kept, !plain, note};
    }
  }
  return {hfe_from_flux(disk), "hfe", extension != "hfe", "saved as an HFE file: a plain image can't hold this disk"};
}

} // namespace vitrine::devices
