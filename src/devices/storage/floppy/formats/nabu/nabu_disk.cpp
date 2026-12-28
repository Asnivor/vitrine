// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Brian Johnson
// Derived from: MAME @ db241df3f0
//               src/lib/formats/nabupc_dsk.cpp (the three formats, their gaps and the bytes before track 0)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/nabu/nabu_disk.h"

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <array>
#include <cstddef>

namespace vitrine::devices {
namespace {

constexpr int kSectors = 5;
constexpr std::size_t kSectorSize = 1024;
constexpr std::uint8_t kSizeCode = 3;
constexpr int kTrackBytes = 6250;
constexpr std::uint8_t kGapByte = 0x4E;
constexpr int kMost40TrackCylinders = 42;

struct Format {
  int cylinders = 0;
  int sides = 0;
  std::array<std::uint8_t, 18> parameters{}; // CP/M's disk parameters, as they are before track 0's sectors
};

constexpr std::array<Format, 3> kFormats = {{
    {40,
     1,
     {0x00, 0x28, 0x00, 0x03, 0x07, 0x00, 0xC2, 0x00, 0x5F, 0x00, 0xE0, 0x00, 0x00, 0x18, 0x01, 0x00, 0x03, 0x07}},
    {40,
     2,
     {0x01, 0x28, 0x00, 0x04, 0x0F, 0x01, 0xC4, 0x00, 0xBF, 0x00, 0xE0, 0x00, 0x00, 0x30, 0x01, 0x00, 0x03, 0x07}},
    {80,
     2,
     {0x02, 0x28, 0x00, 0x04, 0x0F, 0x00, 0x8C, 0x01, 0x7F, 0x01, 0xFC, 0x00, 0x00, 0x61, 0x01, 0x00, 0x03, 0x07}},
}};

std::size_t image_size(const Format& format) {
  return static_cast<std::size_t>(format.cylinders) * static_cast<std::size_t>(format.sides) * kNabuTrackSize;
}

const Format* format_of(std::uint64_t size) {
  for (const Format& format : kFormats) {
    if (size == image_size(format)) {
      return &format;
    }
  }
  return nullptr;
}

std::uint16_t checksum(std::span<const std::uint8_t> bytes) {
  std::uint16_t crc = crc16::kInit;
  for (int mark = 0; mark < 3; ++mark) {
    crc = crc16::update(crc, 0xA1);
  }
  for (const std::uint8_t byte : bytes) {
    crc = crc16::update(crc, byte);
  }
  return crc;
}

// An ID or a data field: twelve zeros, three marks, the bytes and their checksum.
void write_field(MfmTrackWriter& writer, std::span<const std::uint8_t> bytes) {
  constexpr int kSync = 12;
  writer.write_bytes(0, kSync);
  for (int mark = 0; mark < 3; ++mark) {
    writer.write_sync_a1();
  }
  writer.write_bytes(bytes);
  const std::uint16_t crc = checksum(bytes);
  writer.write_byte(static_cast<std::uint8_t>(crc >> 8));
  writer.write_byte(static_cast<std::uint8_t>(crc & 0xFF));
}

void write_parameters(MfmTrackWriter& writer, const Format& format) {
  constexpr std::array<std::uint8_t, 4> kBefore = {0x19, 0x0F, 0x2D, 0x1A};
  writer.write_sync_a1();
  writer.write_sync_a1();
  writer.write_bytes(kGapByte, 12);
  writer.write_bytes(kBefore);
  writer.write_bytes(format.parameters);
}

FluxDisk::Track build_track(std::span<const std::uint8_t> data, const Format& format, int cylinder, int side) {
  constexpr int kGap1 = 32;
  constexpr int kGap2 = 22;
  constexpr int kGap3 = 80;
  MfmTrackWriter writer;
  if (cylinder == 0 && side == 0) {
    write_parameters(writer, format);
  }
  writer.write_bytes(kGapByte, kGap1);
  for (int sector = 0; sector < kSectors; ++sector) {
    const std::array<std::uint8_t, 5> id = {0xFE, static_cast<std::uint8_t>(cylinder), static_cast<std::uint8_t>(side),
                                            static_cast<std::uint8_t>(sector + 1), kSizeCode};
    write_field(writer, id);
    writer.write_bytes(kGapByte, kGap2);
    std::vector<std::uint8_t> field = {0xFB};
    const auto bytes = data.subspan(static_cast<std::size_t>(sector) * kSectorSize, kSectorSize);
    field.insert(field.end(), bytes.begin(), bytes.end());
    write_field(writer, field);
    writer.write_bytes(kGapByte, kGap3);
  }
  constexpr int kCellsPerByte = 16;
  writer.write_bytes(kGapByte, std::max(0, kTrackBytes - writer.cell_count() / kCellsPerByte));
  return writer.build();
}

} // namespace

bool is_nabu_disk_size(std::uint64_t size) { return format_of(size) != nullptr; }

FluxDisk flux_from_nabu(std::span<const std::uint8_t> image) {
  const Format* format = format_of(image.size());
  if (format == nullptr) {
    throw DiskFormatError("Not a NABU PC disk image: they have 200, 400 or 800 KB");
  }
  FluxDisk disk;
  std::size_t at = 0;
  for (int cylinder = 0; cylinder < format->cylinders; ++cylinder) {
    for (int side = 0; side < format->sides; ++side) {
      disk.set_track(cylinder, side, build_track(image.subspan(at, kNabuTrackSize), *format, cylinder, side));
      at += kNabuTrackSize;
    }
  }
  return disk;
}

std::vector<std::uint8_t> nabu_from_flux(const FluxDisk& disk) {
  std::size_t which = 0;
  if (disk.cylinders() > kMost40TrackCylinders) {
    which = 2;
  } else if (disk.sides() > 1) {
    which = 1;
  }
  const Format& format = kFormats[which];
  std::vector<std::uint8_t> image(image_size(format), 0);
  WeakBitRng rng;
  std::size_t at = 0;
  for (int cylinder = 0; cylinder < format.cylinders; ++cylinder) {
    for (int side = 0; side < format.sides; ++side) {
      const FluxDisk::Track track = disk.track(cylinder, side);
      if (track != nullptr) {
        for (const DecodedSector& sector : mfm_format::decode_sectors(*track, rng)) {
          if (!sector.has_data || !sector.data_crc_ok || sector.r < 1 || sector.r > kSectors) {
            continue;
          }
          const std::size_t place = at + static_cast<std::size_t>(sector.r - 1) * kSectorSize;
          std::copy_n(sector.data.begin(), std::min(sector.data.size(), kSectorSize),
                      image.begin() + static_cast<std::ptrdiff_t>(place));
        }
      }
      at += kNabuTrackSize;
    }
  }
  return image;
}

} // namespace vitrine::devices
