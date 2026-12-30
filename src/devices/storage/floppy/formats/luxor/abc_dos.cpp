// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) Curt Coder
// Derived from: MAME @ db241df3f0
//               src/lib/formats/abc800i_dsk.cpp (the table of an ABC 830 track's sectors as DOS counts them)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/luxor/abc_dos.h"

#include <algorithm>
#include <utility>

namespace vitrine::devices {

namespace {

constexpr std::array<std::uint8_t, 16> kPlaces{1, 8, 15, 6, 13, 4, 11, 2, 9, 16, 7, 14, 5, 12, 3, 10};

constexpr std::size_t kDirectory = 16; // its first sector
constexpr std::size_t kEntryBytes = 16;
constexpr std::size_t kNameAt = 4;
constexpr std::size_t kNameBytes = 11;
constexpr std::uint8_t kEnd = 0xFF; // before a file's parts, and after the last
constexpr std::size_t kPartsAt = 4; // in a file's first sector
constexpr std::size_t kPartsEnd = 254;
constexpr std::size_t kClustersOfUnit = 8; // of which a part's first byte counts

// The disks DOS uses, by their size.
struct Shape {
  std::size_t bytes;
  std::size_t cylinders;
  std::size_t sides;
  std::size_t sectors;
  std::size_t cluster; // sectors in one
  std::size_t directory_sectors;
  // DOS's tracks: false for all of side 0 and then side 1; true for the 8-inch disks, whose two sides take turns and
  // whose very first track is left out.
  bool sides_by_turns;

  [[nodiscard]] std::size_t dos_tracks() const { return cylinders * sides - (sides_by_turns ? 1U : 0U); }
  [[nodiscard]] std::size_t dos_sectors() const { return dos_tracks() * sectors; }
};
constexpr std::array<Shape, 3> kShapes{{
    {163840, 40, 1, 16, 1, 8, false},
    {655360, 80, 2, 16, 4, 16, false},
    {1025024, 77, 2, 26, 4, 16, true},
}};

const Shape* shape_of(std::size_t bytes) {
  const auto found = std::ranges::find(kShapes, bytes, &Shape::bytes);
  return found != kShapes.end() ? &*found : nullptr;
}

std::span<const std::uint8_t> sector_of(std::span<const std::uint8_t> image, AbcSectorOrder order, std::size_t sector) {
  const auto offset = abc_dos_offset(image.size(), order, sector);
  return offset ? image.subspan(*offset, kAbcSectorBytes) : std::span<const std::uint8_t>{};
}

// The first of the sectors that two bytes name, of the directory or of a file's list of parts.
std::size_t first_sector(const Shape& shape, std::uint8_t high, std::uint8_t low) {
  return (static_cast<std::size_t>(high) * kClustersOfUnit + (static_cast<std::size_t>(low) >> 5)) * shape.cluster;
}

bool is_entry(std::span<const std::uint8_t> entry) {
  const auto name = entry.subspan(kNameAt, kNameBytes);
  return name[0] != ' ' && std::ranges::all_of(name, [](std::uint8_t c) { return c >= 0x20 && c < 0x7F; });
}

// Whether a sector is marked as the one at `place` of the file with this number; its list of parts is at 0.
bool belongs(std::span<const std::uint8_t> sector, std::uint8_t number, std::size_t place) {
  return sector.size() == kAbcSectorBytes && sector[0] == number &&
         (static_cast<std::size_t>(sector[1]) | static_cast<std::size_t>(sector[2]) << 8) == place;
}

} // namespace

int abc_dos_place(int sector) {
  const auto index = static_cast<std::size_t>(sector - 1); // 0 and below are beyond the end too
  return index < kPlaces.size() ? static_cast<int>(kPlaces[index]) - 1 : -1;
}

std::optional<std::size_t> abc_dos_offset(std::size_t bytes, AbcSectorOrder order, std::size_t sector) {
  const Shape* shape = shape_of(bytes);
  if (shape == nullptr || sector >= shape->dos_sectors()) {
    return std::nullopt;
  }
  const std::size_t dos_track = sector / shape->sectors;
  std::size_t place = sector % shape->sectors;
  std::size_t cylinder = dos_track % shape->cylinders;
  std::size_t side = dos_track / shape->cylinders;
  if (shape->sides_by_turns) {
    cylinder = (dos_track + 1) / 2;
    side = (dos_track + 1) % 2;
  }
  if (shape->sides == 1 && !order.dos_sectors) {
    place =
        static_cast<std::size_t>(std::ranges::find(kPlaces, static_cast<std::uint8_t>(place + 1)) - kPlaces.begin());
  }
  const std::size_t track = order.alternate_sides ? cylinder * shape->sides + side : side * shape->cylinders + cylinder;
  return (track * shape->sectors + place) * kAbcSectorBytes;
}

std::vector<AbcDosFile> abc_dos_files(std::span<const std::uint8_t> image, AbcSectorOrder order) {
  std::vector<AbcDosFile> files;
  const Shape* shape = shape_of(image.size());
  if (shape == nullptr) {
    return files;
  }
  for (std::size_t index = 0; index < shape->directory_sectors; ++index) {
    const auto directory = sector_of(image, order, kDirectory + index);
    for (std::size_t at = 0; at < directory.size(); at += kEntryBytes) {
      const auto entry = directory.subspan(at, kEntryBytes);
      if (!is_entry(entry)) {
        continue;
      }
      const auto number = static_cast<std::uint8_t>(at | index);
      const std::size_t list_sector = first_sector(*shape, entry[0], entry[1]);
      const auto parts = sector_of(image, order, list_sector);
      if (!belongs(parts, number, 0) || parts[3] != kEnd) {
        continue;
      }
      AbcDosFile file;
      std::copy_n(entry.begin() + static_cast<std::ptrdiff_t>(kNameAt), kNameBytes, file.name.begin());
      file.recorded_sectors = static_cast<std::size_t>(entry[2]) | static_cast<std::size_t>(entry[3]) << 8;
      bool whole = true;
      for (std::size_t part = kPartsAt; whole && part < kPartsEnd && parts[part] != kEnd; part += 2) {
        const std::size_t first = first_sector(*shape, parts[part], parts[part + 1]);
        const std::size_t count = (static_cast<std::size_t>(parts[part + 1] & 0x1F) + 1) * shape->cluster;
        for (std::size_t sector = first; whole && sector < first + count; ++sector) {
          if (sector == list_sector) {
            continue;
          }
          whole = belongs(sector_of(image, order, sector), number, file.sectors.size() + 1);
          if (whole) {
            file.sectors.push_back(sector);
          }
        }
      }
      files.push_back(std::move(file));
    }
  }
  return files;
}

std::optional<AbcSectorOrder> abc_sector_order(std::span<const std::uint8_t> image) {
  const Shape* shape = shape_of(image.size());
  if (shape == nullptr) {
    return std::nullopt;
  }
  const AbcSectorOrder other =
      shape->sides == 1 ? AbcSectorOrder{.dos_sectors = true} : AbcSectorOrder{.alternate_sides = true};
  std::optional<AbcSectorOrder> best;
  std::size_t most = 0;
  for (const AbcSectorOrder order : {AbcSectorOrder{}, other}) {
    std::size_t in_place = 0;
    for (const AbcDosFile& file : abc_dos_files(image, order)) {
      in_place += 1 + file.sectors.size();
    }
    if (in_place > most) {
      most = in_place;
      best = order;
    }
  }
  return best;
}

} // namespace vitrine::devices
