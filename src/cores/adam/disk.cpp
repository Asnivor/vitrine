// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:AJR
// Derived from: MAME @ db241df3f0
//               src/lib/formats/adam_dsk.cpp (the .dsk image's geometries, sector interleaves and layout)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/adam/disk.h"

#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <array>

namespace vitrine::cores::adam {

namespace {

constexpr int kSectorBytes = 512;

// The 3.5" images' native interleave: sector number (1-based) at each position.
constexpr std::array<int, 9> kInterleave9 = {1, 5, 9, 4, 8, 3, 7, 2, 6};
constexpr std::array<int, 18> kInterleave18 = {1, 5, 9, 13, 17, 3, 7, 11, 15, 2, 6, 10, 14, 18, 4, 8, 12, 16};

void copy_sector(std::vector<std::uint8_t>& out, std::uint32_t index, std::span<const std::uint8_t> sector) {
  const std::uint32_t at = index * kSectorBytes;
  if (at + kSectorBytes > out.size()) {
    return;
  }
  std::copy_n(sector.begin(), std::min<std::size_t>(kSectorBytes, sector.size()), out.begin() + at);
}

devices::FluxDisk load_525(const std::vector<std::uint8_t>& data, int sides) {
  const int tracks = 40;
  devices::FluxDisk disk;
  disk.declare_geometry(tracks, sides);
  std::uint32_t side_offset = 0;
  // Double-sided 5.25" images store one side after the other; the sector order is the native one (1-8).
  for (int head = 0; head < sides; ++head) {
    for (int cyl = 0; cyl < tracks; ++cyl) {
      std::vector<devices::TrackSector> sectors;
      for (int sector = 0; sector < 8; ++sector) {
        devices::TrackSector ts;
        ts.c = static_cast<std::uint8_t>(cyl);
        ts.h = static_cast<std::uint8_t>(head);
        ts.r = static_cast<std::uint8_t>(sector + 1);
        ts.n = 2;
        const std::uint32_t at = (side_offset + static_cast<std::uint32_t>(sector)) * kSectorBytes;
        ts.data.assign(data.begin() + std::min<std::size_t>(at, data.size()),
                       data.begin() + std::min<std::size_t>(at + kSectorBytes, data.size()));
        ts.data.resize(kSectorBytes, 0);
        sectors.push_back(std::move(ts));
      }
      disk.set_track(cyl, head, devices::mfm_format::build_standard_track(sectors));
      side_offset += 8;
    }
  }
  return disk;
}

devices::FluxDisk load_35(const std::vector<std::uint8_t>& data, int sector_count) {
  const int tracks = 80;
  const int sides = 2;
  devices::FluxDisk disk;
  disk.declare_geometry(tracks, sides);
  const auto& interleave =
      sector_count == 18 ? std::span<const int>(kInterleave18) : std::span<const int>(kInterleave9);
  std::uint32_t sector_offset = 0;
  for (int cyl = 0; cyl < tracks; ++cyl) {
    for (int head = 0; head < sides; ++head) {
      std::vector<devices::TrackSector> by_id(static_cast<std::size_t>(sector_count));
      for (int i = 0; i < sector_count; ++i) {
        // adam_dsk.cpp applies a non-native interleave (5 modulo 8) on the image's sector index.
        const std::uint32_t mangled = sector_offset ^ ((sector_offset & 1u) << 2);
        const std::uint32_t at = mangled * kSectorBytes;
        auto& ts = by_id[static_cast<std::size_t>(interleave[static_cast<std::size_t>(i)] - 1)];
        ts.c = static_cast<std::uint8_t>(cyl);
        ts.h = static_cast<std::uint8_t>(head);
        ts.r = static_cast<std::uint8_t>(interleave[static_cast<std::size_t>(i)]);
        ts.n = 2;
        ts.data.assign(kSectorBytes, 0);
        if (at < data.size()) {
          std::copy_n(data.begin() + at, std::min<std::size_t>(kSectorBytes, data.size() - at), ts.data.begin());
        }
        ++sector_offset;
      }
      disk.set_track(cyl, head, devices::mfm_format::build_standard_track(by_id, 22));
    }
  }
  return disk;
}

constexpr std::array<std::size_t, 4> kDiskSizes{163840, 327680, 737280, 1474560};
constexpr std::size_t kSmallest = 0x2000; // less than this is no disk that was cut short

// Some files stop where the program does, and some go on after the disk with one byte repeated. Made a whole disk.
void make_whole(std::vector<std::uint8_t>& data) {
  if (std::ranges::find(kDiskSizes, data.size()) != kDiskSizes.end() || data.size() < kSmallest) {
    return;
  }
  for (const std::size_t size : kDiskSizes) {
    const auto end = data.begin() + static_cast<std::ptrdiff_t>(std::min(size, data.size()));
    if (std::all_of(end, data.end(), [&](std::uint8_t byte) { return byte == data.back(); })) {
      data.resize(size, 0xE5);
      return;
    }
  }
}

} // namespace

devices::FluxDisk load_dsk(std::span<const std::uint8_t> bytes) {
  if (devices::is_flux_image(bytes)) {
    return devices::load_disk_image(bytes);
  }
  std::vector<std::uint8_t> data(bytes.begin(), bytes.end());
  make_whole(data);
  if (data.size() == 163840) {
    return load_525(data, 1);
  }
  if (data.size() == 327680) {
    return load_525(data, 2);
  }
  if (data.size() == 737280) {
    return load_35(data, 9);
  }
  if (data.size() == 1474560) {
    return load_35(data, 18);
  }
  throw devices::DiskFormatError("not an Adam .dsk image (expected 160K, 320K, 720K or 1.44M)");
}

std::vector<std::uint8_t> dsk_from_flux(const devices::FluxDisk& disk) {
  const int tracks = disk.cylinders() > 0 ? disk.cylinders() : 40;
  const int sides = disk.sides() > 0 ? disk.sides() : 1;
  devices::WeakBitRng rng;
  // The 3.5" formats are recognised by their 9 or 18 sectors a track on track 0.
  std::size_t sectors_per_track = 8;
  if (tracks >= 80 && sides >= 2) {
    int count = 0;
    if (const auto track = disk.track(0, 0); track != nullptr) {
      count = static_cast<int>(devices::mfm_format::decode_sectors(*track, rng).size());
    }
    if (count == 9 || count == 18) {
      sectors_per_track = static_cast<std::size_t>(count);
    }
  }
  const bool wide = sectors_per_track != 8;
  const int out_tracks = wide ? 80 : 40;
  const int out_sides = wide ? 2 : sides;
  const std::size_t sector_count =
      static_cast<std::size_t>(out_tracks) * static_cast<std::size_t>(out_sides) * sectors_per_track;
  std::vector<std::uint8_t> out(sector_count * kSectorBytes, 0);
  const std::vector<int>& interleave =
      sectors_per_track == 18
          ? std::vector<int>(kInterleave18.begin(), kInterleave18.end())
          : (sectors_per_track == 9 ? std::vector<int>(kInterleave9.begin(), kInterleave9.end()) : std::vector<int>{});
  std::uint32_t sector_offset = 0;
  const auto one_track = [&](int cyl, int head) {
    const auto track = disk.track(cyl, head);
    std::vector<devices::DecodedSector> sectors;
    if (track != nullptr) {
      sectors = devices::mfm_format::decode_sectors(*track, rng);
    }
    for (std::size_t i = 0; i < sectors_per_track; ++i) {
      const int want = wide ? interleave[i] : static_cast<int>(i + 1);
      const devices::DecodedSector* found = nullptr;
      for (const auto& s : sectors) {
        if (s.r == want && s.has_data) {
          found = &s;
          break;
        }
      }
      if (found == nullptr) {
        ++sector_offset;
        continue;
      }
      std::uint32_t index = sector_offset;
      if (wide) {
        index = sector_offset ^ ((sector_offset & 1u) << 2);
      }
      copy_sector(out, index, found->data);
      ++sector_offset;
    }
  };
  if (wide) {
    for (int cyl = 0; cyl < out_tracks; ++cyl) {
      for (int head = 0; head < out_sides; ++head) {
        one_track(cyl, head);
      }
    }
  } else {
    // 5.25" images store one side after the other (MAME's adam_dsk save).
    for (int head = 0; head < out_sides; ++head) {
      for (int cyl = 0; cyl < out_tracks; ++cyl) {
        one_track(cyl, head);
      }
    }
  }
  return out;
}

} // namespace vitrine::cores::adam
