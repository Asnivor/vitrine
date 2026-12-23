// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/pc/pc_formats.h"

#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/media/fm_format.h"

#include <algorithm>
#include <string_view>

namespace vitrine::devices {
namespace {

constexpr int kSectorBytes = 512;
// A turn at each density, in whole bytes of cells: 250 kbit/s at 300 rpm, 500 kbit/s at 360 and at 300, 1 Mbit/s at
// 300.
constexpr int kDoubleDensityCells = 100'000;
constexpr int kHighDensity525Cells = 166'656;
constexpr int kHighDensity35Cells = 200'000;
constexpr int kExtraDensityCells = 400'000;

// Every format IBM and Microsoft gave a disk, and those of the usual formatting programs.
constexpr DiskGeometry kGeometries[] = {
    {40, 1, 8, 512, 1, 80},                            // 160K
    {40, 1, 9, 512, 1, 80},                            // 180K
    {40, 1, 10, 512, 1, 34},                           // 200K
    {40, 2, 8, 512, 1, 80},                            // 320K
    {40, 2, 9, 512, 1, 80},                            // 360K
    {40, 2, 10, 512, 1, 34},                           // 400K
    {80, 2, 8, 512, 1, 80},                            // 640K
    {80, 2, 9, 512, 1, 80},                            // 720K
    {80, 2, 10, 512, 1, 34},                           // 800K
    {80, 2, 15, 512, 1, 84},                           // 1.2M
    {80, 2, 18, 512, 1, 108},                          // 1.44M
    {80, 2, 20, 512, 1, 40},  {80, 2, 21, 512, 1, 12}, // 1.68M, Microsoft's
    {82, 2, 21, 512, 1, 12},  {80, 2, 36, 512, 1, 83}, // 2.88M
};

int word(std::span<const std::uint8_t> data, std::size_t at) { return data[at] | data[at + 1] << 8; }
std::size_t long_word(std::span<const std::uint8_t> data, std::size_t at) {
  return static_cast<std::size_t>(word(data, at)) | static_cast<std::size_t>(word(data, at + 2)) << 16;
}

std::size_t image_bytes(const DiskGeometry& geometry) {
  return static_cast<std::size_t>(geometry.cylinders) * static_cast<std::size_t>(geometry.heads) *
         static_cast<std::size_t>(geometry.sectors_per_track) * static_cast<std::size_t>(geometry.sector_size);
}

// The gap after the last sector drawn out to a whole turn.
FluxDisk::Track padded(const FluxDisk::Track& track, int turn) {
  if (track->cell_count() >= turn) {
    return track;
  }
  const int cells = track->cell_count() / 8 * 8;
  std::vector<std::uint8_t> packed(track->packed_cells().begin(), track->packed_cells().begin() + cells / 8);
  std::vector<std::uint8_t> weak = track->weak_mask();
  MfmTrackWriter gap;
  gap.write_bytes(0x4E, (turn - cells) / 16);
  const auto tail = gap.build();
  packed.insert(packed.end(), tail->packed_cells().begin(), tail->packed_cells().begin() + tail->cell_count() / 8);
  if (!weak.empty()) {
    weak.resize(packed.size());
  }
  return std::make_shared<const MfmTrack>(std::move(packed), cells + tail->cell_count(), std::move(weak));
}

// A Teledisk image keeps the sectors and nothing of the track between them, so its tracks are given the length of a
// turn: a short one is drawn out, and one whose sector is said to be longer than the disk ends where the turn does.
FluxDisk with_whole_turns(const FluxDisk& source) {
  constexpr int kShortestHighDensity = 8000 * 16;
  std::vector<int> lengths;
  for (int cylinder = 0; cylinder < source.cylinders(); ++cylinder) {
    if (const FluxDisk::Track track = source.track(cylinder, 0)) {
      lengths.push_back(track->cell_count());
    }
  }
  if (lengths.empty()) {
    return source;
  }
  std::nth_element(lengths.begin(), lengths.begin() + static_cast<std::ptrdiff_t>(lengths.size() / 2), lengths.end());
  const int turn = lengths[lengths.size() / 2] < kShortestHighDensity ? kDoubleDensityCells
                   : source.cylinders() <= 80                         ? kHighDensity525Cells
                                                                      : kHighDensity35Cells;
  FluxDisk disk;
  for (int cylinder = 0; cylinder < source.cylinders(); ++cylinder) {
    for (int side = 0; side < source.sides(); ++side) {
      FluxDisk::Track track = source.track(cylinder, side);
      if (!track) {
        continue;
      }
      if (track->cell_count() > turn + turn / 20) {
        const std::span<const std::uint8_t> cells = track->packed_cells();
        track = std::make_shared<const MfmTrack>(std::vector<std::uint8_t>(cells.begin(), cells.begin() + turn / 8),
                                                 turn, std::vector<std::uint8_t>{});
      }
      disk.set_track(cylinder, side, padded(track, turn));
    }
  }
  disk.declare_geometry(source.cylinders(), source.sides());
  return disk;
}

int turn_cells(int track_bytes, int cylinders) {
  if (track_bytes <= 11 * kSectorBytes) {
    return kDoubleDensityCells;
  }
  if (track_bytes > 24 * kSectorBytes) {
    return kExtraDensityCells;
  }
  return track_bytes <= 16 * kSectorBytes && cylinders <= 80 ? kHighDensity525Cells : kHighDensity35Cells;
}

} // namespace

std::optional<DiskGeometry> pc_disk_geometry(std::span<const std::uint8_t> image) {
  if (image.size() < kSectorBytes) {
    return std::nullopt;
  }
  const auto of_shape = [](int sectors, int heads, std::size_t bytes) -> std::optional<DiskGeometry> {
    for (const DiskGeometry& geometry : kGeometries) {
      if (geometry.sectors_per_track == sectors && geometry.heads == heads && image_bytes(geometry) == bytes) {
        return geometry;
      }
    }
    return std::nullopt;
  };
  // The parameter block, if it agrees with itself: the sector's size, the count of sectors, sectors a track, heads.
  const int total = word(image, 0x13);
  if (word(image, 0x0B) == kSectorBytes && total != 0) {
    if (auto geometry = of_shape(word(image, 0x18), word(image, 0x1A), static_cast<std::size_t>(total) * kSectorBytes);
        geometry && image.size() <= image_bytes(*geometry)) {
      return geometry;
    }
  }
  for (const DiskGeometry& geometry : kGeometries) {
    if (image_bytes(geometry) == image.size()) {
      return geometry;
    }
  }
  // One cut off after its last used sector, which some imaging programs do.
  for (const DiskGeometry& geometry : kGeometries) {
    if (image.size() < image_bytes(geometry) && image.size() % kSectorBytes == 0) {
      return geometry;
    }
  }
  return std::nullopt;
}

FluxDisk flux_from_pc_sectors(std::span<const std::uint8_t> image, const DiskGeometry& geometry) {
  FluxDisk plain = flux_from_raw_sectors(image, geometry);
  FluxDisk disk;
  const int turn = turn_cells(geometry.sectors_per_track * geometry.sector_size, geometry.cylinders);
  for (int cylinder = 0; cylinder < geometry.cylinders; ++cylinder) {
    for (int head = 0; head < geometry.heads; ++head) {
      disk.set_track(cylinder, head, padded(plain.track(cylinder, head), turn));
    }
  }
  disk.declare_geometry(geometry.cylinders, geometry.heads);
  return disk;
}

std::vector<std::uint8_t> pc_sectors_from_flux(const FluxDisk& disk, const DiskGeometry& geometry) {
  std::vector<std::uint8_t> image(image_bytes(geometry));
  WeakBitRng rng;
  const auto size = static_cast<std::size_t>(geometry.sector_size);
  for (int cylinder = 0; cylinder < geometry.cylinders; ++cylinder) {
    for (int head = 0; head < geometry.heads; ++head) {
      const FluxDisk::Track track = disk.track(cylinder, head);
      if (!track) {
        continue;
      }
      const int first = (cylinder * geometry.heads + head) * geometry.sectors_per_track;
      for (const DecodedSector& sector : mfm_format::decode_sectors(*track, rng)) {
        const int index = sector.r - geometry.first_sector_id;
        if (index >= 0 && index < geometry.sectors_per_track && sector.has_data && sector.data.size() == size) {
          std::copy(sector.data.begin(), sector.data.end(),
                    image.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(first + index) * size));
        }
      }
    }
  }
  return image;
}

// ---- ImageDisk ----

bool is_imd(std::span<const std::uint8_t> image) {
  constexpr std::string_view kSignature = "IMD ";
  return image.size() > 32 && std::equal(kSignature.begin(), kSignature.end(), image.begin());
}

FluxDisk flux_from_imd(std::span<const std::uint8_t> image) {
  constexpr std::uint8_t kEndOfComment = 0x1A;
  constexpr int kCylinderMap = 0x80;
  constexpr int kHeadMap = 0x40;
  constexpr int kSizeTable = 0xFF;
  auto at = static_cast<std::size_t>(std::find(image.begin(), image.end(), kEndOfComment) - image.begin()) + 1;
  const auto take = [&](std::size_t count) {
    if (at + count > image.size()) {
      throw DiskFormatError("The IMD image ends in the middle of a track.");
    }
    const auto part = image.subspan(at, count);
    at += count;
    return part;
  };
  FluxDisk disk;
  while (at < image.size()) {
    const auto header = take(5);
    const int mode = header[0];
    const int cylinder = header[1];
    const int head = header[2] & 1;
    const std::size_t count = header[3];
    const int size_code = header[4];
    if (mode > 5) {
      throw DiskFormatError("The IMD image has a track in a mode that isn't known.");
    }
    const auto numbers = take(count);
    const auto cylinders = (header[2] & kCylinderMap) != 0 ? take(count) : std::span<const std::uint8_t>{};
    const auto heads = (header[2] & kHeadMap) != 0 ? take(count) : std::span<const std::uint8_t>{};
    const auto sizes = size_code == kSizeTable ? take(count * 2) : std::span<const std::uint8_t>{};
    std::vector<TrackSector> sectors(count);
    std::size_t total = 0;
    for (std::size_t i = 0; i < count; ++i) {
      TrackSector& sector = sectors[i];
      const std::size_t size =
          sizes.empty() ? std::size_t{128} << (size_code & 7) : static_cast<std::size_t>(word(sizes, i * 2));
      sector.c = cylinders.empty() ? static_cast<std::uint8_t>(cylinder) : cylinders[i];
      sector.h = heads.empty() ? static_cast<std::uint8_t>(head) : heads[i];
      sector.r = numbers[i];
      while ((std::size_t{128} << sector.n) < size && sector.n < 7) {
        ++sector.n;
      }
      total += size;
      // 0: nothing could be read. Then pairs, plain and all one byte: good, deleted, bad, and deleted and bad.
      const int kind = take(1)[0];
      if (kind == 0) {
        sector.no_data = true;
        continue;
      }
      if (kind > 8) {
        throw DiskFormatError("The IMD image has a sector of a kind that isn't known.");
      }
      if ((kind & 1) != 0) {
        const auto data = take(size);
        sector.data.assign(data.begin(), data.end());
      } else {
        sector.data.assign(size, take(1)[0]);
      }
      sector.deleted = kind == 3 || kind == 4 || kind >= 7;
      sector.data_crc_error = kind >= 5;
    }
    if (count == 0) {
      continue;
    }
    if (mode < 3) {
      disk.set_track(cylinder, head, fm_format::build_standard_track(sectors));
      continue;
    }
    const bool high = mode == 3;
    const int turn = !high                                     ? kDoubleDensityCells
                     : total <= std::size_t{16} * kSectorBytes ? kHighDensity525Cells
                                                               : kHighDensity35Cells;
    // What the sectors leave of the turn is shared out, up to the usual gap.
    const int room = turn / 16 - 160 - static_cast<int>(total) - static_cast<int>(count) * 62;
    const int gap = std::clamp(room / static_cast<int>(count), 1, 80);
    disk.set_track(cylinder, head, padded(mfm_format::build_standard_track(sectors, gap), turn));
  }
  return disk;
}

// ---- HxC's MFM ----

bool is_hxc_mfm(std::span<const std::uint8_t> image) {
  constexpr std::string_view kSignature = "HXCMFM";
  return image.size() > 32 && std::equal(kSignature.begin(), kSignature.end(), image.begin()) && image[6] == 0;
}

FluxDisk flux_from_hxc_mfm(std::span<const std::uint8_t> image) {
  if (!is_hxc_mfm(image)) {
    throw DiskFormatError("Expected an HxC MFM image.");
  }
  constexpr std::size_t kEntryBytes = 11;
  const int tracks = word(image, 7);
  const int sides = image[9];
  const std::size_t list = long_word(image, 15);
  const auto entry = [&](int index) { return list + static_cast<std::size_t>(index) * kEntryBytes; };
  FluxDisk disk;
  for (int index = 0; index < tracks * sides; ++index) {
    if (entry(index) + kEntryBytes > image.size()) {
      throw DiskFormatError("The MFM image's list of tracks is cut off.");
    }
    const auto header = image.subspan(entry(index), kEntryBytes);
    const std::size_t size = long_word(header, 3);
    const std::size_t offset = long_word(header, 7);
    if (size == 0) {
      continue;
    }
    if (offset > image.size() || size > image.size() - offset) {
      throw DiskFormatError("The MFM image is cut off.");
    }
    std::vector<std::uint8_t> cells(size);
    for (std::size_t i = 0; i < size; ++i) {
      // The first cell is the top bit there, the bottom one here.
      std::uint8_t value = image[offset + i];
      value = static_cast<std::uint8_t>((value & 0x55) << 1 | (value & 0xAA) >> 1);
      value = static_cast<std::uint8_t>((value & 0x33) << 2 | (value & 0xCC) >> 2);
      cells[i] = static_cast<std::uint8_t>(value << 4 | value >> 4);
    }
    const int count = static_cast<int>(size * 8);
    std::vector<std::uint8_t> weak = weak_runs(cells, count);
    disk.set_track(word(header, 0), header[2],
                   std::make_shared<const MfmTrack>(std::move(cells), count, std::move(weak)));
  }
  return disk;
}

PcDisk load_pc_disk(std::span<const std::uint8_t> image) {
  if (is_imd(image)) {
    return {flux_from_imd(image), std::nullopt, "imd"};
  }
  if (is_hxc_mfm(image)) {
    return {flux_from_hxc_mfm(image), std::nullopt, "mfm"};
  }
  if (is_td0(image)) {
    return {with_whole_turns(load_disk_image(image)), std::nullopt, {}};
  }
  if (is_ipf(image) || is_ct_raw(image) || is_hfe(image) || is_hfe_v3(image) || is_scp(image) || is_cpc_dsk(image) ||
      is_fdi(image) || is_flux_stream_set(image)) {
    return {load_disk_image(image), std::nullopt, {}};
  }
  const auto geometry = pc_disk_geometry(image);
  if (!geometry) {
    throw DiskFormatError("This isn't the size of any PC disk, nor an image of a kind that is known.");
  }
  return {flux_from_pc_sectors(image, *geometry), geometry, "img"};
}

} // namespace vitrine::devices
