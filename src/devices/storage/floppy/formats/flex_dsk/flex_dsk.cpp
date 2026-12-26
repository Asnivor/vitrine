// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/flex_dsk/flex_dsk.h"

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/fm_format.h"

#include <algorithm>
#include <array>
#include <cstddef>

namespace vitrine::devices {
namespace {

constexpr int kFlexSector = 256;
constexpr std::uint8_t kFill = 0xFF;
constexpr std::uint8_t kIdMark = 0xFE;
constexpr std::uint8_t kDataMark = 0xFB;

// The order round the track of a disk that POLYSYS formatted, for the time to be right.
constexpr std::array<std::uint8_t, 15> kPolyOrder = {1, 6, 11, 4, 9, 14, 2, 7, 12, 5, 10, 15, 3, 8, 13};

std::size_t image_size(const FlexGeometry& geometry) {
  return static_cast<std::size_t>(geometry.cylinders * geometry.sides * geometry.sectors * geometry.sector_size);
}

std::uint8_t length_code(int size) {
  std::uint8_t code = 0;
  while ((128 << code) < size) {
    ++code;
  }
  return code;
}

// It loads the stack pointer and branches.
bool is_6800_boot(std::span<const std::uint8_t> sector) {
  constexpr std::uint8_t kLoadStack = 0x8E;
  constexpr std::uint8_t kBranch = 0x20;
  return sector.size() > 3 && sector[0] == kLoadStack && sector[3] == kBranch;
}

FluxDisk::Track build_track(const FlexGeometry& geometry, int cylinder, int side, std::span<const std::uint8_t> data) {
  constexpr int kSync = 6;
  constexpr int kIdGap = 11;
  constexpr int kFirstGap = 16;
  constexpr int kEightInchBytes = 5208;
  constexpr int kFiveInchBytes = 3125;
  constexpr int kOverhead = 33; // of a sector, besides its data and the gap after it
  const int track_bytes = geometry.eight_inch() ? kEightInchBytes : kFiveInchBytes;
  const int gap =
      (track_bytes - kFirstGap) / geometry.sectors - geometry.sector_size - kOverhead - 1; // even all round

  FmTrackWriter writer;
  const auto field = [&](std::uint8_t mark, std::span<const std::uint8_t> bytes) {
    writer.write_bytes(0, kSync);
    writer.write_byte(mark, FmTrackWriter::kMarkClock);
    writer.write_bytes(bytes);
    const std::uint16_t crc = fm_format::crc(mark, bytes.data(), bytes.size());
    writer.write_byte(static_cast<std::uint8_t>(crc >> 8));
    writer.write_byte(static_cast<std::uint8_t>(crc & 0xFF));
  };
  writer.write_bytes(kFill, kFirstGap);
  for (int place = 0; place < geometry.sectors; ++place) {
    const bool skewed = geometry.sectors == static_cast<int>(kPolyOrder.size());
    const int sector = skewed ? kPolyOrder[static_cast<std::size_t>(place)] - 1 : place;
    // A 6800's boot sector is numbered 0, and the next 2: the ROM reads on from sector 0 until a number is missing.
    const bool boot = cylinder == 0 && side == 0 && sector == 0 && is_6800_boot(data);
    const std::array<std::uint8_t, 4> id = {static_cast<std::uint8_t>(cylinder), static_cast<std::uint8_t>(side),
                                            static_cast<std::uint8_t>(boot ? 0 : side * geometry.sectors + sector + 1),
                                            length_code(geometry.sector_size)};
    field(kIdMark, id);
    writer.write_bytes(kFill, kIdGap);
    field(kDataMark, data.subspan(static_cast<std::size_t>(sector * geometry.sector_size),
                                  static_cast<std::size_t>(geometry.sector_size)));
    writer.write_bytes(kFill, gap);
  }
  writer.pad_to(track_bytes * FmTrackWriter::kCellsPerByte, kFill);
  return writer.build();
}

} // namespace

std::optional<FlexGeometry> flex_geometry(std::span<const std::uint8_t> image) {
  // The Poly's CP/M disks, by their boot sector: one for the 6809, which hands over to the Z80.
  constexpr std::array<std::uint8_t, 4> kPolyCpm = {0x86, 0xC3, 0xB7, 0x00};
  constexpr std::array<int, 2> kCpmCylinders = {77, 76};
  if (image.size() > kPolyCpm.size() && std::equal(kPolyCpm.begin(), kPolyCpm.end(), image.begin())) {
    for (const int cylinders : kCpmCylinders) {
      const FlexGeometry geometry{cylinders, 2, 8, 512};
      if (image.size() == image_size(geometry)) {
        return geometry;
      }
    }
  }
  constexpr std::size_t kInformation = 0x200;
  constexpr std::size_t kLastTrack = kInformation + 38;
  constexpr std::size_t kLastSector = kInformation + 39;
  if (image.size() <= kLastSector) {
    return std::nullopt;
  }
  constexpr int kMostCylinders = 80;
  constexpr int kEightInchSectors = 15;
  constexpr int kFiveInchSectors = 10;
  const int cylinders = image[kLastTrack] + 1;
  const int sectors = image[kLastSector];
  FlexGeometry geometry;
  if (sectors == kFiveInchSectors || sectors == kEightInchSectors) {
    geometry = {cylinders, 1, sectors, kFlexSector};
  } else if (sectors == 2 * kFiveInchSectors || sectors == 2 * kEightInchSectors) {
    geometry = {cylinders, 2, sectors / 2, kFlexSector};
  } else {
    return std::nullopt;
  }
  // Some images lack their last sector or have one more track than they say.
  const std::size_t size = image_size(geometry);
  const std::size_t track = size / static_cast<std::size_t>(cylinders);
  const bool fits = image.size() + kFlexSector >= size && image.size() <= size + track;
  return fits && cylinders <= kMostCylinders ? std::optional(geometry) : std::nullopt;
}

bool is_flex_disk(std::span<const std::uint8_t> image) { return flex_geometry(image).has_value(); }

FluxDisk flux_from_flex(std::span<const std::uint8_t> image) {
  const auto geometry = flex_geometry(image);
  if (!geometry) {
    throw DiskFormatError("not a FLEX, POLYSYS or Poly CP/M disk image");
  }
  std::vector<std::uint8_t> data(image.begin(), image.end());
  data.resize(image_size(*geometry));
  const auto track_size = static_cast<std::size_t>(geometry->sectors * geometry->sector_size);
  FluxDisk disk;
  std::size_t at = 0;
  for (int cylinder = 0; cylinder < geometry->cylinders; ++cylinder) {
    for (int side = 0; side < geometry->sides; ++side) {
      disk.set_track(cylinder, side, build_track(*geometry, cylinder, side, std::span(data).subspan(at, track_size)));
      at += track_size;
    }
  }
  return disk;
}

std::vector<std::uint8_t> flex_from_flux(const FluxDisk& disk) {
  WeakBitRng rng;
  FlexGeometry geometry{disk.cylinders(), std::max(disk.sides(), 1), 0, 0};
  std::vector<std::vector<DecodedSector>> tracks;
  for (int cylinder = 0; cylinder < geometry.cylinders; ++cylinder) {
    for (int side = 0; side < geometry.sides; ++side) {
      const auto track = disk.track(cylinder, side);
      tracks.push_back(track != nullptr ? fm_format::decode_sectors(*track, rng) : std::vector<DecodedSector>{});
      if (side == 0) {
        for (const DecodedSector& sector : tracks.back()) {
          geometry.sectors = std::max<int>(geometry.sectors, sector.r);
          geometry.sector_size = std::max(geometry.sector_size, sector.size_bytes());
        }
      }
    }
  }
  std::vector<std::uint8_t> image(image_size(geometry));
  const auto track_size = static_cast<std::size_t>(geometry.sectors * geometry.sector_size);
  for (std::size_t index = 0; index < tracks.size(); ++index) {
    const int first = static_cast<int>(index) % geometry.sides * geometry.sectors + 1;
    const auto out = std::span(image).subspan(index * track_size, track_size);
    for (const DecodedSector& sector : tracks[index]) {
      const int place = index == 0 && sector.r == 0 ? 0 : sector.r - first; // (a 6800's boot sector)
      if (place >= 0 && place < geometry.sectors && sector.data.size() == static_cast<std::size_t>(geometry.sector_size)) {
        std::ranges::copy(sector.data, out.begin() + static_cast<std::ptrdiff_t>(place) * geometry.sector_size);
      }
    }
  }
  return image;
}

} // namespace vitrine::devices
