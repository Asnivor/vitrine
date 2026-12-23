// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/cortex_dsk/cortex_dsk.h"

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/fm_format.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string_view>

namespace vitrine::devices {
namespace {

constexpr std::string_view kName = "CORTEX DISK";
constexpr std::size_t kTrailer = 16;
constexpr int kSectors = 16;
constexpr int kIdBytes = 4;
constexpr int kCheckBytes = 2;
constexpr std::uint8_t kFill = 0xFF;
constexpr std::uint8_t kMark = 0xA1;
constexpr std::uint8_t kFmId = 0xFE;
constexpr std::uint8_t kFmData = 0xFB;

std::size_t data_size(const CortexGeometry& geometry) {
  return static_cast<std::size_t>(geometry.cylinders * geometry.sides * kSectors * geometry.sector_size());
}

std::uint16_t check(std::uint16_t crc, std::span<const std::uint8_t> bytes) {
  for (const std::uint8_t byte : bytes) {
    crc = crc16::update(crc, byte);
  }
  return crc;
}

std::uint16_t check_after_marks() {
  constexpr std::array<std::uint8_t, 3> kMarks = {kMark, kMark, kMark};
  return check(crc16::kInit, kMarks);
}

// The gaps are those the ROM's and CDOS's commands ask for: 22 bytes after an ID, or 11 in FM.
FluxDisk::Track mfm_track(std::span<const std::uint8_t> data, int cylinder, int side) {
  constexpr int kSync = 12;
  constexpr int kIdGap = 22;
  constexpr int kSectorGap = 60;
  constexpr int kTrackBytes = 6250;
  constexpr int kSectorSize = 256;
  MfmTrackWriter writer;
  const auto field = [&](std::span<const std::uint8_t> bytes) {
    writer.write_bytes(0, kSync);
    for (int mark = 0; mark < 3; ++mark) {
      writer.write_sync_a1();
    }
    writer.write_bytes(bytes);
    const std::uint16_t crc = check(check_after_marks(), bytes);
    writer.write_byte(static_cast<std::uint8_t>(crc >> 8));
    writer.write_byte(static_cast<std::uint8_t>(crc & 0xFF));
  };
  writer.write_bytes(kFill, kSectorGap);
  for (int sector = 0; sector < kSectors; ++sector) {
    const std::array<std::uint8_t, kIdBytes> id = {static_cast<std::uint8_t>(cylinder), static_cast<std::uint8_t>(side),
                                                   static_cast<std::uint8_t>(sector + 1), 1};
    field(id);
    writer.write_bytes(kFill, kIdGap);
    field(data.subspan(static_cast<std::size_t>(sector * kSectorSize), kSectorSize));
    writer.write_bytes(kFill, kSectorGap);
  }
  writer.write_bytes(kFill, kTrackBytes - writer.cell_count() / 16);
  return writer.build();
}

FluxDisk::Track fm_track(std::span<const std::uint8_t> data, int cylinder, int side) {
  constexpr int kSync = 6;
  constexpr int kIdGap = 11;
  constexpr int kSectorGap = 25;
  constexpr int kTrackBytes = 3125;
  constexpr int kSectorSize = 128;
  FmTrackWriter writer;
  const auto field = [&](std::uint8_t mark, std::span<const std::uint8_t> bytes) {
    writer.write_bytes(0, kSync);
    writer.write_byte(mark, FmTrackWriter::kMarkClock);
    writer.write_bytes(bytes);
    const std::uint16_t crc = check(crc16::update(crc16::kInit, mark), bytes);
    writer.write_byte(static_cast<std::uint8_t>(crc >> 8));
    writer.write_byte(static_cast<std::uint8_t>(crc & 0xFF));
  };
  writer.write_bytes(kFill, kSectorGap);
  for (int sector = 0; sector < kSectors; ++sector) {
    const std::array<std::uint8_t, kIdBytes> id = {static_cast<std::uint8_t>(cylinder), static_cast<std::uint8_t>(side),
                                                   static_cast<std::uint8_t>(sector + 1), 0};
    field(kFmId, id);
    writer.write_bytes(kFill, kIdGap);
    field(kFmData, data.subspan(static_cast<std::size_t>(sector * kSectorSize), kSectorSize));
    writer.write_bytes(kFill, kSectorGap);
  }
  writer.pad_to(kTrackBytes * FmTrackWriter::kCellsPerByte, kFill);
  return writer.build();
}

// Puts a track's good sectors where they belong in `out`.
void read_mfm_track(const MfmTrack& track, std::span<std::uint8_t> out) {
  constexpr int kSectorSize = 256;
  constexpr int kCellsPerByte = 16;
  constexpr int kReach = 60 * kCellsPerByte; // from an ID to its data
  WeakBitRng rng;
  MfmTrackReader reader(track, rng);
  const int count = track.cell_count();
  int run = 0;
  int sector = -1;
  int id_end = 0;
  for (int cell = 0; cell < count + kReach; ++cell) {
    if (track.window16(cell % count) != MfmTrackWriter::kSyncA1) {
      continue;
    }
    ++run;
    cell += kCellsPerByte - 1;
    if (track.window16((cell + 1) % count) == MfmTrackWriter::kSyncA1) {
      continue;
    }
    const bool field = run == 3;
    run = 0;
    if (!field) {
      continue;
    }
    int at = (cell + 1) % count;
    if (sector >= 0 && cell - id_end < kReach) {
      const auto bytes = reader.read_bytes(at, kSectorSize + kCheckBytes);
      if (check(check_after_marks(), bytes) == 0) {
        std::copy_n(bytes.begin(), kSectorSize, out.begin() + static_cast<std::ptrdiff_t>(sector) * kSectorSize);
      }
      sector = -1;
      continue;
    }
    const auto id = reader.read_bytes(at, kIdBytes + kCheckBytes);
    const int number = id[2];
    const bool good = check(check_after_marks(), id) == 0 && number >= 1 && number <= kSectors;
    sector = good ? number - 1 : -1;
    id_end = cell + (kIdBytes + kCheckBytes) * kCellsPerByte;
  }
}

} // namespace

bool has_cortex_trailer(std::span<const std::uint8_t> image) {
  return image.size() > kTrailer &&
         std::equal(kName.begin(), kName.end(), image.end() - static_cast<std::ptrdiff_t>(kTrailer),
                    [](char character, std::uint8_t byte) { return static_cast<std::uint8_t>(character) == byte; });
}

std::optional<CortexGeometry> cortex_geometry(std::span<const std::uint8_t> image) {
  if (has_cortex_trailer(image)) {
    constexpr std::size_t kTracks = 12;
    const auto trailer = image.last(kTrailer);
    const CortexGeometry geometry{trailer[kTracks], trailer[kTracks + 1], trailer[kTracks + 2] == 2};
    const bool usual = (geometry.cylinders == 40 || geometry.cylinders == 80) && geometry.sides >= 1 &&
                       geometry.sides <= 2 && image.size() == data_size(geometry) + kTrailer;
    return usual ? std::optional(geometry) : std::nullopt;
  }
  // The most likely disk of a size.
  constexpr std::array<CortexGeometry, 4> kPlain = {{{80, 2, true}, {40, 2, true}, {40, 1, true}, {40, 1, false}}};
  for (const CortexGeometry& geometry : kPlain) {
    if (image.size() == data_size(geometry)) {
      return geometry;
    }
  }
  return std::nullopt;
}

FluxDisk flux_from_cortex(std::span<const std::uint8_t> image) {
  const auto geometry = cortex_geometry(image);
  if (!geometry) {
    throw DiskFormatError("not a Cortex disk image: its size is of none of the Cortex's formats");
  }
  FluxDisk disk;
  const auto track_size = static_cast<std::size_t>(kSectors * geometry->sector_size());
  std::size_t at = 0;
  for (int cylinder = 0; cylinder < geometry->cylinders; ++cylinder) {
    for (int side = 0; side < geometry->sides; ++side) {
      const auto data = image.subspan(at, track_size);
      disk.set_track(cylinder, side,
                     geometry->double_density ? mfm_track(data, cylinder, side) : fm_track(data, cylinder, side));
      at += track_size;
    }
  }
  return disk;
}

CortexGeometry cortex_geometry(const FluxDisk& disk) {
  constexpr int kShort = 40;
  constexpr int kLong = 80;
  const auto first = disk.track(0, 0);
  WeakBitRng rng;
  const bool single = first != nullptr && !fm_format::decode_sectors(*first, rng).empty();
  return {disk.cylinders() > kShort ? kLong : kShort, std::max(disk.sides(), 1), !single};
}

std::vector<std::uint8_t> cortex_from_flux(const FluxDisk& disk) {
  const CortexGeometry geometry = cortex_geometry(disk);
  std::vector<std::uint8_t> image(data_size(geometry));
  const auto track_size = static_cast<std::size_t>(kSectors * geometry.sector_size());
  std::size_t at = 0;
  for (int cylinder = 0; cylinder < geometry.cylinders; ++cylinder) {
    for (int side = 0; side < geometry.sides; ++side) {
      const auto out = std::span(image).subspan(at, track_size);
      at += track_size;
      const auto track = disk.track(cylinder, side);
      if (track == nullptr) {
        continue;
      }
      if (geometry.double_density) {
        read_mfm_track(*track, out);
        continue;
      }
      WeakBitRng rng;
      for (const DecodedSector& sector : fm_format::decode_sectors(*track, rng)) {
        const int number = sector.r;
        if (number >= 1 && number <= kSectors && sector.data.size() == 128) {
          std::ranges::copy(sector.data, out.begin() + static_cast<std::ptrdiff_t>(number - 1) * 128);
        }
      }
    }
  }
  image.insert(image.end(), kName.begin(), kName.end());
  image.push_back(0);
  image.push_back(static_cast<std::uint8_t>(geometry.cylinders));
  image.push_back(static_cast<std::uint8_t>(geometry.sides));
  image.push_back(geometry.double_density ? 2 : 1);
  image.push_back(0);
  return image;
}

} // namespace vitrine::devices
