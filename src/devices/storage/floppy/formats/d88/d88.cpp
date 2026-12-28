// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Miodrag Milanovic, Olivier Galibert, Dirk Best
// Derived from: MAME @ db241df3f0 src/lib/formats/d88_dsk.cpp and src/lib/formats/2d_dsk.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/d88/d88.h"

#include "devices/storage/floppy/formats/fm11/fm11_raw.h"
#include "devices/storage/floppy/media/fm_format.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

// D88 stores one absolute offset per cylinder face. Zero leaves that face unformatted.
constexpr int kHeader = 0x2B0;
constexpr int kProtect = 0x1A;
constexpr int kMedia = 0x1B;
constexpr int kLength = 0x1C;
constexpr int kDirectory = 0x20;
constexpr int kSectorHeader = 16;
constexpr int kCount = 4;
constexpr int kDensity = 6;
constexpr int kSingleDensity = 0x40;
constexpr int kDeleted = 7;
constexpr int kStatus = 8;
constexpr int kSize = 14;

std::size_t little(std::span<const std::uint8_t> image, std::size_t offset, int bytes) {
  std::size_t result = 0;
  for (int i = 0; i < bytes; ++i) {
    result |= static_cast<std::size_t>(image[offset + i]) << (8 * i);
  }
  return result;
}

void store(std::vector<std::uint8_t>& image, std::size_t offset, std::size_t value, int bytes) {
  for (int i = 0; i < bytes; ++i) {
    image[offset + i] = static_cast<std::uint8_t>(value >> (8 * i));
  }
}

} // namespace

bool is_d88(std::span<const std::uint8_t> image) {
  return image.size() >= kHeader && little(image, kLength, 4) == image.size() &&
         (image[kMedia] == 0 || image[kMedia] == 0x10 || image[kMedia] == 0x20 || image[kMedia] == 0x30 ||
          image[kMedia] == 0x40);
}

std::vector<std::span<const std::uint8_t>> joined_d88(std::span<const std::uint8_t> file) {
  constexpr std::size_t kMost = 64;
  std::vector<std::span<const std::uint8_t>> disks;
  while (!file.empty()) {
    const std::size_t length = file.size() < kHeader ? 0 : little(file, kLength, 4);
    if (length < kHeader || length > file.size() || !is_d88(file.first(length)) || disks.size() == kMost) {
      return {};
    }
    disks.push_back(file.first(length));
    file = file.subspan(length);
  }
  return disks.size() > 1 ? disks : std::vector<std::span<const std::uint8_t>>{};
}

FluxDisk flux_from_d88(std::span<const std::uint8_t> image) {
  if (!is_d88(image)) {
    throw DiskFormatError("Expected a single 2D or 2DD D88 disk.");
  }
  FluxDisk disk;
  disk.write_protected = image[kProtect] != 0;
  const int heads = image[kMedia] == 0x30 || image[kMedia] == 0x40 ? 1 : 2;
  disk.declare_geometry(image[kMedia] == 0 || image[kMedia] == 0x30 ? 40 : 80, heads);
  for (int entry = kDirectory; entry < kHeader; entry += 4) {
    auto offset = little(image, entry, 4);
    // a dump cut short has its last tracks begin at the file's end (the SMC-777's compilations)
    if (offset == 0 || offset == image.size()) {
      continue;
    }
    if (offset < kHeader || offset > image.size() - kSectorHeader) {
      throw DiskFormatError("Invalid D88 track offset.");
    }
    auto count = little(image, offset + kCount, 2);
    // Broken VFMAN converters store 0x1000 where the sector count is 0x10.
    // Derived from: MAME @ db241df3f0 src/lib/formats/d88_dsk.cpp's broken-converter handling.
    if (count == 0x1000) {
      count = 0x10;
    }
    if (count > 256) {
      throw DiskFormatError("Too many sectors on a D88 track.");
    }
    std::vector<TrackSector> sectors;
    bool fm = true;
    for (std::size_t i = 0; i < count; ++i) {
      if (offset > image.size() || kSectorHeader > image.size() - offset) {
        break;
      }
      const auto header = image.subspan(offset, kSectorHeader);
      offset += kSectorHeader;
      const auto length = little(header, kSize, 2);
      // MAME advances by the actual data-size field and stops cleanly when that
      // field runs beyond the file. Wild D88 images use zero or mismatched sizes.
      if (length > image.size() - offset || length > 65536) {
        break;
      }
      auto& sector = sectors.emplace_back();
      sector.c = header[0];
      sector.h = header[1];
      sector.r = header[2];
      sector.n = header[3];
      fm = fm && header[kDensity] == kSingleDensity;
      sector.deleted = header[kDeleted] != 0;
      sector.id_crc_error = header[kStatus] == 0xA0;
      sector.data_crc_error = header[kStatus] == 0xB0;
      sector.no_data = length == 0 || header[kStatus] == 0xF0;
      const auto data = image.subspan(offset, length);
      sector.data.assign(data.begin(), data.end());
      sector.data_size_override = static_cast<int>(length);
      offset += length;
    }
    if (!sectors.empty()) {
      const int face = (entry - kDirectory) / 4;
      disk.set_track(face / heads, face % heads,
                     fm ? fm_format::build_standard_track(sectors)
                        : mfm_format::build_standard_track(sectors, kSharp2D.gap3));
    }
  }
  return disk;
}

FluxDisk flux_from_2d(std::span<const std::uint8_t> image) {
  if (image.size() != kSharp2DBytes) {
    throw DiskFormatError("A Sharp 2D disk must contain 320 KiB.");
  }
  return flux_from_raw_sectors(image, kSharp2D);
}

std::vector<std::uint8_t> sharp_2d_from_flux(const FluxDisk& disk) {
  std::vector<std::uint8_t> image(kSharp2DBytes);
  WeakBitRng rng;
  for (int face = 0; face < 80; ++face) {
    if (const auto track = disk.track(face / 2, face % 2)) {
      for (const auto& sector : mfm_format::decode_sectors(*track, rng)) {
        if (sector.r >= 1 && sector.r <= 16 && sector.data.size() == 256) {
          std::copy(sector.data.begin(), sector.data.end(), image.begin() + (face * 16 + sector.r - 1) * 256);
        }
      }
    }
  }
  return image;
}

std::vector<std::uint8_t> d88_from_flux(const FluxDisk& disk) {
  std::vector<std::uint8_t> image(kHeader);
  image[kProtect] = disk.write_protected ? 0x10 : 0;
  constexpr std::uint8_t k2D = 0;
  constexpr std::uint8_t k2Dd = 0x10;
  constexpr std::uint8_t k2Hd = 0x20;
  image[kMedia] = is_high_density(disk) ? k2Hd : disk.cylinders() > 40 ? k2Dd : k2D;
  WeakBitRng rng;
  for (int face = 0; face < std::min(164, disk.cylinders() * 2); ++face) {
    const auto track = disk.track(face / 2, face % 2);
    if (!track) {
      continue;
    }
    auto sectors = mfm_format::decode_sectors(*track, rng);
    const bool fm = sectors.empty();
    if (fm) {
      sectors = fm_format::decode_sectors(*track, rng);
    }
    if (!sectors.empty()) {
      store(image, kDirectory + face * 4, image.size(), 4);
    }
    for (const auto& sector : sectors) {
      const auto offset = image.size();
      image.resize(offset + kSectorHeader);
      image[offset] = sector.c;
      image[offset + 1] = sector.h;
      image[offset + 2] = sector.r;
      image[offset + 3] = sector.n;
      store(image, offset + kCount, sectors.size(), 2);
      image[offset + kDensity] = fm ? kSingleDensity : 0;
      image[offset + kDeleted] = sector.deleted ? 0x10 : 0;
      image[offset + kStatus] = !sector.id_crc_ok ? 0xA0 : !sector.has_data ? 0xF0 : !sector.data_crc_ok ? 0xB0 : 0;
      store(image, offset + kSize, sector.data.size(), 2);
      image.insert(image.end(), sector.data.begin(), sector.data.end());
    }
  }
  store(image, kLength, image.size(), 4);
  return image;
}

} // namespace vitrine::devices
