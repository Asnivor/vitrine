// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Olivier Galibert
// Derived from: MAME @ db241df3f0 src/lib/formats/dim_dsk.cpp (the DIM types' layouts)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/x68000/x68000_formats.h"

#include <algorithm>
#include <string_view>

namespace vitrine::devices {
namespace {

constexpr std::size_t kHeaderBytes = 256;
constexpr std::size_t kTrackFlags = 1;
constexpr std::size_t kSignature = 0xAB;
constexpr std::string_view kSignatureText = "DIFC HEADER";
constexpr int kTracksIn2Hd = 170;

struct Layout {
  int type;
  int cylinders;
  int sectors;
  int size_code;
  int gap3;
};

constexpr Layout kLayouts[] = {
    {0, 77, 8, 3, 116},  // 2HD
    {1, 80, 9, 3, 57},   // 2HS
    {2, 80, 15, 2, 84},  // 2HC
    {3, 80, 9, 3, 57},   // 2HDE
    {9, 80, 18, 2, 84},  // 2HQ
    {17, 77, 26, 1, 51}, // N88-BASIC
};

const Layout& layout_of(int type) {
  for (const Layout& layout : kLayouts) {
    if (layout.type == type) {
      return layout;
    }
  }
  throw DiskFormatError("This DIM image is of a type that isn't known.");
}

std::uint8_t sector_id(const Layout& layout, int track, int index) {
  // 2HS numbers its sectors from 10, all but the boot sector.
  if (layout.type == 1 && (track != 0 || index != 0)) {
    return static_cast<std::uint8_t>(index + 10);
  }
  return static_cast<std::uint8_t>(index + 1);
}

std::shared_ptr<const MfmTrack> padded(std::shared_ptr<const MfmTrack> track, int revolution) {
  if (track->cell_count() >= revolution) {
    return track;
  }
  const int cells = track->cell_count() / 8 * 8;
  std::vector<std::uint8_t> packed(track->packed_cells().begin(), track->packed_cells().begin() + cells / 8);
  std::vector<std::uint8_t> weak = track->weak_mask();
  MfmTrackWriter gap;
  gap.write_bytes(0x4E, (revolution - cells) / 16);
  const auto tail = gap.build();
  const auto tail_bytes = static_cast<std::ptrdiff_t>(tail->cell_count() / 8);
  packed.insert(packed.end(), tail->packed_cells().begin(), tail->packed_cells().begin() + tail_bytes);
  if (!weak.empty()) {
    weak.resize(packed.size() + 1);
  }
  return std::make_shared<const MfmTrack>(std::move(packed), cells + tail->cell_count(), std::move(weak));
}

// Sectors of one track from `data`, which has room for them all.
std::shared_ptr<const MfmTrack> track_from(const Layout& layout, int track, std::span<const std::uint8_t> data) {
  const std::size_t size = std::size_t{128} << layout.size_code;
  std::vector<TrackSector> sectors(static_cast<std::size_t>(layout.sectors));
  for (std::size_t i = 0; i < sectors.size(); ++i) {
    TrackSector& sector = sectors[i];
    sector.c = static_cast<std::uint8_t>(track / 2);
    sector.h = static_cast<std::uint8_t>(track % 2);
    sector.r = sector_id(layout, track, static_cast<int>(i));
    sector.n = static_cast<std::uint8_t>(layout.size_code);
    const auto bytes = data.subspan(i * size, size);
    sector.data.assign(bytes.begin(), bytes.end());
  }
  return padded(mfm_format::build_standard_track(sectors, layout.gap3), k2HdRevolutionCells);
}

void store_track(const Layout& layout, int track, const FluxDisk& disk, std::span<std::uint8_t> data) {
  const auto cells = disk.track(track / 2, track % 2);
  if (!cells) {
    return;
  }
  const std::size_t size = std::size_t{128} << layout.size_code;
  WeakBitRng rng;
  for (const DecodedSector& sector : mfm_format::decode_sectors(*cells, rng)) {
    if (sector.data.size() != size) {
      continue;
    }
    for (int i = 0; i < layout.sectors; ++i) {
      if (sector.r == sector_id(layout, track, i)) {
        std::copy(sector.data.begin(), sector.data.end(), data.begin() + static_cast<std::ptrdiff_t>(i * size));
      }
    }
  }
}

std::size_t track_bytes(const Layout& layout) {
  return static_cast<std::size_t>(layout.sectors) * (std::size_t{128} << layout.size_code);
}

// Whether a track's data is in the file: all are in a file of full length, only the flagged ones in a shorter one.
bool stored(std::span<const std::uint8_t> image, const Layout& layout, int track) {
  const std::size_t full = kHeaderBytes + track_bytes(layout) * static_cast<std::size_t>(layout.cylinders) * 2;
  return image.size() >= full ||
         (track < kTracksIn2Hd && image[kTrackFlags + static_cast<std::size_t>(track)] != 0);
}

} // namespace

bool is_dim(std::span<const std::uint8_t> image) {
  return image.size() > kHeaderBytes &&
         std::equal(kSignatureText.begin(), kSignatureText.end(), image.begin() + kSignature,
                    [](char a, std::uint8_t b) { return static_cast<std::uint8_t>(a) == b; });
}

FluxDisk flux_from_dim(std::span<const std::uint8_t> image) {
  if (!is_dim(image)) {
    throw DiskFormatError("Expected a DIM disk image.");
  }
  const Layout& layout = layout_of(image[0]);
  const std::size_t bytes = track_bytes(layout);
  FluxDisk disk;
  disk.declare_geometry(layout.cylinders, 2);
  std::size_t offset = kHeaderBytes;
  for (int track = 0; track < layout.cylinders * 2; ++track) {
    if (!stored(image, layout, track)) {
      const std::vector<std::uint8_t> blank(bytes, 0xE5);
      disk.set_track(track / 2, track % 2, track_from(layout, track, blank));
      continue;
    }
    if (bytes > image.size() - offset) {
      throw DiskFormatError("This DIM image is cut short.");
    }
    disk.set_track(track / 2, track % 2, track_from(layout, track, image.subspan(offset, bytes)));
    offset += bytes;
  }
  return disk;
}

std::vector<std::uint8_t> dim_from_flux(const FluxDisk& disk, std::span<const std::uint8_t> original) {
  if (!is_dim(original)) {
    throw DiskFormatError("Expected a DIM disk image.");
  }
  const Layout& layout = layout_of(original[0]);
  const std::size_t bytes = track_bytes(layout);
  std::vector<std::uint8_t> image(original.begin(), original.begin() + kHeaderBytes);
  image.resize(kHeaderBytes + bytes * static_cast<std::size_t>(layout.cylinders) * 2, 0xE5);
  for (int track = 0; track < layout.cylinders * 2; ++track) {
    if (track < kTracksIn2Hd) {
      image[kTrackFlags + static_cast<std::size_t>(track)] = 1;
    }
    store_track(layout, track, disk, std::span(image).subspan(kHeaderBytes + bytes * static_cast<std::size_t>(track),
                                                              bytes));
  }
  return image;
}

FluxDisk flux_from_xdf(std::span<const std::uint8_t> image) {
  if (image.size() != kX68000DiskBytes) {
    throw DiskFormatError("An X68000 2HD disk image holds 1,261,568 bytes.");
  }
  const Layout& layout = kLayouts[0];
  const std::size_t bytes = track_bytes(layout);
  FluxDisk disk;
  disk.declare_geometry(layout.cylinders, 2);
  for (int track = 0; track < layout.cylinders * 2; ++track) {
    disk.set_track(track / 2, track % 2,
                   track_from(layout, track, image.subspan(bytes * static_cast<std::size_t>(track), bytes)));
  }
  return disk;
}

std::vector<std::uint8_t> xdf_from_flux(const FluxDisk& disk) {
  const Layout& layout = kLayouts[0];
  const std::size_t bytes = track_bytes(layout);
  std::vector<std::uint8_t> image(kX68000DiskBytes, 0xE5);
  for (int track = 0; track < layout.cylinders * 2; ++track) {
    store_track(layout, track, disk, std::span(image).subspan(bytes * static_cast<std::size_t>(track), bytes));
  }
  return image;
}

FluxDisk with_full_tracks(const FluxDisk& disk, int revolution_cells) {
  FluxDisk result;
  result.write_protected = disk.write_protected;
  result.declare_geometry(disk.cylinders(), disk.sides());
  for (int cylinder = 0; cylinder < disk.cylinders(); ++cylinder) {
    for (int side = 0; side < disk.sides(); ++side) {
      if (const auto track = disk.track(cylinder, side)) {
        result.set_track(cylinder, side, padded(track, revolution_cells));
      }
    }
  }
  return result;
}

FluxDisk with_full_2hd_tracks(const FluxDisk& disk) { return with_full_tracks(disk, k2HdRevolutionCells); }

} // namespace vitrine::devices
