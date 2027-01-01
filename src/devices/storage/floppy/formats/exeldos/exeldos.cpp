// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/exeldos/exeldos.h"

#include <algorithm>
#include <array>
#include <string_view>

namespace vitrine::devices {
namespace {

using Bytes = std::span<const std::uint8_t>;

constexpr std::array<std::uint8_t, 6> kMarks{0xA5, 0x5A, 0x55, 0xAA, 0x00, 0xFF};
constexpr std::size_t kTaken = 16; // a bit for each unit, the lowest first
constexpr std::size_t kFirstEntry = 2, kEntries = 28, kEntry = 18, kExtension = 13, kPointer = 16, kNext = 510;
constexpr std::uint8_t kDescriptor = 0xFD;
constexpr std::size_t kPieces = 13, kPiece = 3, kMostPieces = 81;

std::size_t word(Bytes b, std::size_t at) { return static_cast<std::size_t>(b[at] << 8 | b[at + 1]); }

std::string text(Bytes b) {
  std::string out(reinterpret_cast<const char*>(b.data()), b.size());
  out.erase(out.find_last_not_of(std::string_view(" \0", 2)) + 1);
  return out;
}

bool is_catalogue(Bytes unit) { return unit[0] == 0xD0 && unit[1] == 0x0D; }

void read_descriptor(Bytes disk, ExelDosFile& file) {
  const std::size_t units = disk.size() / ExelDos::kUnit;
  if (file.descriptor >= units) {
    return;
  }
  const Bytes d = disk.subspan(file.descriptor * ExelDos::kUnit, ExelDos::kSector);
  if (d[0] != kDescriptor) {
    return;
  }
  file.write_protected = (d[1] & 0x01) != 0;
  file.delete_protected = (d[1] & 0x02) != 0;
  file.relative = (d[1] & 0x20) != 0;
  file.records = word(d, 2);
  file.record_length = word(d, 4);
  for (std::size_t i = 0; i < kMostPieces; ++i) {
    const std::size_t at = kPieces + i * kPiece;
    const ExelDosFile::Piece piece{word(d, at), d[at + 2]};
    if (piece.unit == 0 || piece.unit + piece.units > units) {
      break;
    }
    file.pieces.push_back(piece);
  }
}

} // namespace

std::size_t ExelDosFile::units() const {
  std::size_t sum = 0;
  for (const Piece& piece : pieces) {
    sum += piece.units;
  }
  return sum;
}

DiskGeometry exeldos_geometry(int sides) {
  DiskGeometry geometry;
  geometry.cylinders = static_cast<int>(ExelDos::kTracks);
  geometry.heads = sides;
  geometry.sectors_per_track = static_cast<int>(ExelDos::kTrackSectors);
  geometry.sector_size = static_cast<int>(ExelDos::kSector);
  geometry.first_sector_id = 0;
  geometry.gap3 = 54;
  return geometry;
}

bool is_exeldos_disk(Bytes start, std::uint64_t size) {
  return (size == ExelDos::kSide || size == 2 * ExelDos::kSide) && start.size() >= 2 * ExelDos::kUnit &&
         std::ranges::equal(start.first(kMarks.size()), kMarks) && is_catalogue(start.subspan(ExelDos::kUnit));
}

std::vector<ExelDosFile> exeldos_files(Bytes disk) {
  std::vector<ExelDosFile> files;
  const std::size_t units = disk.size() / ExelDos::kUnit;
  std::vector<bool> seen(units);
  for (std::size_t at = 1; at < units && !seen[at];) {
    seen[at] = true;
    const Bytes unit = disk.subspan(at * ExelDos::kUnit, ExelDos::kUnit);
    if (!is_catalogue(unit)) {
      break;
    }
    for (std::size_t i = 0; i < kEntries; ++i) {
      const Bytes entry = unit.subspan(kFirstEntry + i * kEntry, kEntry);
      if (entry[0] < 0x21 || entry[0] > 0x7E) {
        continue;
      }
      ExelDosFile file;
      file.name = text(entry.first(kExtension));
      file.extension = text(entry.subspan(kExtension, kPointer - kExtension));
      file.descriptor = word(entry, kPointer);
      read_descriptor(disk, file);
      files.push_back(std::move(file));
    }
    at = word(unit, kNext);
  }
  return files;
}

std::vector<std::uint8_t> exeldos_read(Bytes disk, const ExelDosFile& file) {
  std::vector<std::uint8_t> out;
  for (const ExelDosFile::Piece& piece : file.pieces) {
    const Bytes bytes = disk.subspan(piece.unit * ExelDos::kUnit, piece.units * ExelDos::kUnit);
    out.insert(out.end(), bytes.begin(), bytes.end());
  }
  // A file kept as one record (a BASIC program) is as long as that; what more records say of a length isn't known.
  if (file.records == 1 && file.record_length != 0 && file.record_length < out.size()) {
    out.resize(file.record_length);
  }
  return out;
}

std::vector<std::uint8_t> exeldos_sectors(Bytes image) {
  if (is_exeldos_disk(image, image.size())) {
    return {image.begin(), image.end()};
  }
  std::vector<std::uint8_t> out;
  try {
    const FluxDisk disk = load_disk_image(image);
    WeakBitRng random;
    // An image can have room for a second side that was never written.
    const auto second = disk.sides() > 1 ? disk.track(0, 1) : nullptr;
    const std::size_t sides = second && !mfm_format::decode_sectors(*second, random).empty() ? 2 : 1;
    out.resize(sides * ExelDos::kSide);
    for (std::size_t track = 0; track < sides * ExelDos::kTracks; ++track) {
      const auto flux = disk.track(static_cast<int>(track / sides), static_cast<int>(track % sides));
      if (!flux) {
        continue;
      }
      for (const auto& sector : mfm_format::decode_sectors(*flux, random)) {
        if (sector.r < ExelDos::kTrackSectors && sector.has_data && sector.data.size() == ExelDos::kSector) {
          std::ranges::copy(sector.data, out.begin() + static_cast<std::ptrdiff_t>(
                                                           (track * ExelDos::kTrackSectors + sector.r) * ExelDos::kSector));
        }
      }
    }
  } catch (const DiskFormatError&) {
    return {};
  }
  return is_exeldos_disk(out, out.size()) ? out : std::vector<std::uint8_t>{};
}

bool exeldos_unit_taken(Bytes disk, std::size_t unit) { return (disk[kTaken + unit / 8] >> (unit % 8) & 1) != 0; }

} // namespace vitrine::devices
