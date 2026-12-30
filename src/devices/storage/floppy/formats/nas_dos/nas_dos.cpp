// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/nas_dos/nas_dos.h"

#include <algorithm>
#include <string>

namespace vitrine::devices {
namespace {

constexpr std::size_t kEntry = 16;
constexpr std::uint8_t kDeleted = 0xFE, kUnused = 0xFF;

} // namespace

DiskGeometry nas_dos_geometry(int sides) {
  DiskGeometry geometry;
  geometry.cylinders = static_cast<int>(NasDos::kTracks);
  geometry.heads = sides;
  geometry.sectors_per_track = static_cast<int>(NasDos::kTrackSectors);
  geometry.sector_size = static_cast<int>(NasDos::kSector);
  geometry.first_sector_id = 1;
  geometry.gap3 = 54;
  return geometry;
}

std::optional<NasDosFile> nas_dos_file(std::span<const std::uint8_t, kEntry> entry) {
  if (entry[0] >= kDeleted) {
    return std::nullopt;
  }
  const auto word = [&](std::size_t at) { return static_cast<std::uint16_t>(entry[at] | entry[at + 1] << 8); };
  NasDosFile file;
  std::ranges::copy(entry.first<8>(), file.name.begin());
  file.starts_at = word(8);
  file.loads_at = word(10);
  if (entry[12] >= NasDos::kTracks || entry[13] < 1 || entry[13] > NasDos::kTrackSectors) {
    return file; // of no sectors: the entry is damaged
  }
  file.first_sector = entry[12] * NasDos::kTrackSectors + entry[13] - 1;
  file.sectors = std::min<std::size_t>(word(14), NasDos::kSectors - file.first_sector);
  return file;
}

bool is_nas_dos_disk(std::span<const std::uint8_t> start, std::uint64_t size) {
  if ((size != NasDos::kSide && size != 2 * NasDos::kSide) || start.size() < NasDos::kDirectory + kEntry) {
    return false;
  }
  // Formatting leaves FF after the name, and nothing else is ever put there.
  const auto after = start.subspan(NasDos::kName + kEntry, NasDos::kSector - kEntry);
  if (!std::ranges::all_of(after, [](std::uint8_t byte) { return byte == 0xFF; })) {
    return false;
  }
  const auto entry = start.subspan(NasDos::kDirectory).first<kEntry>();
  if (entry[0] == kUnused) { // a new disk: a name and no files
    const auto name = start.subspan(NasDos::kName).first<8>();
    return std::ranges::all_of(name, [](std::uint8_t byte) { return byte >= 0x20 && byte < 0x7F; });
  }
  const auto file = nas_dos_file(entry);
  return entry[0] == kDeleted || (file && file->sectors != 0);
}

bool nas_dos_has(std::span<const std::uint8_t> track, std::string_view name) {
  std::string wanted(name);
  wanted.resize(8, ' ');
  for (std::size_t at = NasDos::kDirectory; at + kEntry <= std::min(track.size(), NasDos::kDirectoryEnd); at += kEntry) {
    const auto entry = track.subspan(at).first<kEntry>();
    if (entry[0] == kUnused) {
      break;
    }
    if (std::ranges::equal(entry.first<8>(), wanted, {}, {}, [](char c) { return static_cast<std::uint8_t>(c); })) {
      return true;
    }
  }
  return false;
}

} // namespace vitrine::devices
