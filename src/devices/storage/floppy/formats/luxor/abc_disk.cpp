// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) Curt Coder
// Derived from: MAME src/lib/formats/abc800_dsk.cpp and abc800i_dsk.cpp (the geometries, the sides' order, the
//               sector interleave and how an interleaved image is told)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/luxor/abc_disk.h"

#include "devices/storage/floppy/formats/imd/imd.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <array>
#include <cctype>

namespace vitrine::devices {

namespace {

struct AbcGeometry {
  int cylinders;
  int sides;
  int sectors;
  int sector_size;
  bool fm;
  bool high_density;

  [[nodiscard]] std::size_t track_bytes() const {
    return static_cast<std::size_t>(sectors) * static_cast<std::size_t>(sector_size);
  }
  [[nodiscard]] std::size_t bytes() const {
    return track_bytes() * static_cast<std::size_t>(cylinders) * static_cast<std::size_t>(sides);
  }
};

constexpr std::array<AbcGeometry, 4> kGeometries{{
    {40, 1, 16, 128, true, false},
    {40, 1, 16, 256, false, false},
    {80, 2, 16, 256, false, false},
    {77, 2, 26, 256, false, true},
}};

// The place in an interleaved image's track of each sector, 1 to 16 on the disk.
constexpr std::array<std::uint8_t, 16> kDoubleDensityOrder{1, 8, 15, 6, 13, 4, 11, 2, 9, 16, 7, 14, 5, 12, 3, 10};
constexpr std::size_t kDirectoryMark = 0x810;
constexpr std::uint8_t kDirectoryEntry = 0x03;

const AbcGeometry* geometry_of(std::size_t bytes) {
  for (const auto& geometry : kGeometries) {
    if (geometry.bytes() == bytes) {
      return &geometry;
    }
  }
  return nullptr;
}

std::size_t sector_offset(const AbcGeometry& geometry, int cylinder, int side, int sector, bool interleaved) {
  const auto track = static_cast<std::size_t>(side) * static_cast<std::size_t>(geometry.cylinders) +
                     static_cast<std::size_t>(cylinder);
  const auto index = static_cast<std::size_t>(sector - 1);
  const std::size_t place = interleaved ? static_cast<std::size_t>(kDoubleDensityOrder[index]) - 1U : index;
  return track * geometry.track_bytes() + place * static_cast<std::size_t>(geometry.sector_size);
}

FluxDisk load_sectors(std::span<const std::uint8_t> data, const AbcGeometry& geometry) {
  const bool interleaved = is_interleaved_abc_disk(data);
  FluxDisk disk;
  for (int cylinder = 0; cylinder < geometry.cylinders; ++cylinder) {
    for (int side = 0; side < geometry.sides; ++side) {
      std::vector<TrackSector> sectors;
      for (int sector = 1; sector <= geometry.sectors; ++sector) {
        TrackSector entry;
        entry.c = static_cast<std::uint8_t>(cylinder);
        entry.h = static_cast<std::uint8_t>(side);
        entry.r = static_cast<std::uint8_t>(sector);
        entry.n = geometry.sector_size == 256 ? 1 : 0;
        const auto source =
            data.subspan(sector_offset(geometry, cylinder, side, sector, interleaved),
                         static_cast<std::size_t>(geometry.sector_size));
        entry.data.assign(source.begin(), source.end());
        sectors.push_back(std::move(entry));
      }
      disk.set_track(cylinder, side, build_fitting_track(sectors, geometry.fm, geometry.high_density));
    }
  }
  disk.declare_geometry(geometry.cylinders, geometry.sides);
  return disk;
}

std::vector<std::uint8_t> sectors_of(const FluxDisk& disk, const AbcGeometry& geometry, bool interleaved) {
  std::vector<std::uint8_t> image(geometry.bytes(), 0);
  WeakBitRng rng{0};
  for (int cylinder = 0; cylinder < geometry.cylinders; ++cylinder) {
    for (int side = 0; side < geometry.sides; ++side) {
      const auto track = disk.track(cylinder, side);
      if (!track) {
        continue;
      }
      for (const auto& sector : mfm_format::decode_sectors(*track, rng)) {
        if (!sector.has_data || sector.r < 1 || sector.r > geometry.sectors ||
            sector.data.size() != static_cast<std::size_t>(geometry.sector_size)) {
          continue;
        }
        std::copy(sector.data.begin(), sector.data.end(),
                  image.begin() +
                      static_cast<std::ptrdiff_t>(sector_offset(geometry, cylinder, side, sector.r, interleaved)));
      }
    }
  }
  return image;
}

std::string extension_of(std::string_view name) {
  const auto dot = name.rfind('.');
  std::string extension(dot == std::string_view::npos ? std::string_view{} : name.substr(dot + 1));
  for (char& c : extension) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return extension;
}

} // namespace

bool is_abc_disk_size(std::size_t bytes) { return geometry_of(bytes) != nullptr; }

bool is_interleaved_abc_disk(std::span<const std::uint8_t> data) {
  return data.size() == kGeometries[1].bytes() && data[kDirectoryMark] == kDirectoryEntry;
}

FluxDisk load_abc_disk(std::span<const std::uint8_t> data) {
  if (is_td0(data)) {
    return flux_from_td0(data);
  }
  if (is_imd(data)) {
    return flux_from_imd(data);
  }
  if (const auto* geometry = geometry_of(data.size())) {
    return load_sectors(data, *geometry);
  }
  if (!is_known_disk_image(data)) {
    throw DiskFormatError("not a Luxor ABC disk image: " + std::to_string(data.size()) + " bytes");
  }
  return load_disk_image(data);
}

std::optional<WrittenDisk> write_abc_disk(const FluxDisk& disk, std::string_view name, bool interleaved) {
  // The layout the disk has: its first formatted track's sectors, and how many cylinders and sides
  int sectors = 0;
  std::size_t sector_size = 0;
  WeakBitRng rng{0};
  for (int cylinder = 0; cylinder < disk.cylinders() && sectors == 0; ++cylinder) {
    if (const auto track = disk.track(cylinder, 0)) {
      for (const auto& sector : mfm_format::decode_sectors(*track, rng)) {
        ++sectors;
        sector_size = sector.data.size();
      }
    }
  }
  const AbcGeometry* geometry = &kGeometries[1];
  for (const auto& candidate : kGeometries) {
    if (candidate.sectors == sectors && static_cast<std::size_t>(candidate.sector_size) == sector_size &&
        candidate.sides == std::max(disk.sides(), 1)) {
      geometry = &candidate;
    }
  }
  const std::string extension = extension_of(name) == "dsk" ? "dsk" : "img";
  auto image = sectors_of(disk, *geometry, interleaved && geometry == &kGeometries[1]);
  if (geometry == &kGeometries[1] && is_interleaved_abc_disk(image) != interleaved) {
    image = sectors_of(disk, *geometry, !interleaved); // the order a reader will take it for
  }
  return checked_disk(disk, std::move(image), extension,
                      [](std::span<const std::uint8_t> written) { return load_abc_disk(written); });
}

} // namespace vitrine::devices
