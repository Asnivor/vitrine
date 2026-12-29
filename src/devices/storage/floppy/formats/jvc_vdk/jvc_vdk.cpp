// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Dragon's and the Tandy Color Computer's disk images, VDK and JVC (README.md). The layouts are those XRoar's
// vdisk.c reads (the VDK header after PC-Dragon II's source; the JVC header's fields and the >88-track rule);
// the code is Vitrine's own.

#include "devices/storage/floppy/formats/jvc_vdk/jvc_vdk.h"

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

struct Geometry {
  int cylinders = 0, heads = 1, sectors = 18, size_code = 1, first = 1, attr = 0;
};

FluxDisk build(std::span<const std::uint8_t> d, std::size_t at, const Geometry& g) {
  const int ssize = 128 << g.size_code;
  FluxDisk disk;
  std::size_t pos = at;
  for (int c = 0; c < g.cylinders; ++c) {
    for (int h = 0; h < g.heads; ++h) {
      std::vector<TrackSector> secs;
      for (int s = 0; s < g.sectors; ++s) {
        TrackSector ts;
        ts.c = static_cast<std::uint8_t>(c);
        ts.h = static_cast<std::uint8_t>(h);
        ts.r = static_cast<std::uint8_t>(g.first + s);
        ts.n = static_cast<std::uint8_t>(g.size_code);
        pos += static_cast<std::size_t>(g.attr);  // (the attribute byte before each sector's data)
        ts.data.assign(static_cast<std::size_t>(ssize), 0);
        for (int k = 0; k < ssize && pos + static_cast<std::size_t>(k) < d.size(); ++k) {
          ts.data[static_cast<std::size_t>(k)] = d[pos + static_cast<std::size_t>(k)];
        }
        pos += static_cast<std::size_t>(ssize);
        secs.push_back(std::move(ts));
      }
      // 18 sectors of 256 in a 6250-byte track want a short gap 3 (DragonDOS formats with 24)
      disk.set_track(c, h, mfm_format::build_standard_track(secs, g.sectors >= 18 ? 24 : 54));
    }
  }
  return disk;
}

// The disk's sectors in JVC order (each track's sectors first..first+n-1), unreadable ones zero.
std::vector<std::uint8_t> sectors_of(const FluxDisk& disk, int sectors, int ssize, int first) {
  const int heads = std::max(1, std::min(2, disk.sides()));
  const auto track_bytes = static_cast<std::size_t>(sectors * ssize);
  std::vector<std::uint8_t> out(static_cast<std::size_t>(disk.cylinders() * heads) * track_bytes, 0);
  WeakBitRng rng;
  for (int c = 0; c < disk.cylinders(); ++c) {
    for (int h = 0; h < heads; ++h) {
      const auto track = disk.track(c, h);
      if (!track) continue;
      const auto base = static_cast<std::size_t>(c * heads + h) * track_bytes;
      for (const auto& s : mfm_format::decode_sectors(*track, rng)) {
        const int idx = s.r - first;
        if (idx >= 0 && idx < sectors && s.has_data) {
          std::copy_n(s.data.begin(), std::min<std::size_t>(static_cast<std::size_t>(ssize), s.data.size()),
                      out.begin() + static_cast<std::ptrdiff_t>(base + static_cast<std::size_t>(idx * ssize)));
        }
      }
    }
  }
  return out;
}

// Whether an OS-9 disk's first sector says that it has two sides: its count of sectors is the image's, it has 18 a
// track, and bit 0 of its format byte is set (OS-9's identification sector).
bool os9_says_two_sides(std::span<const std::uint8_t> d) {
  constexpr std::size_t kSectorSize = 256;
  constexpr std::size_t kSectorsPerTrack = 18;
  constexpr std::size_t kFormat = 0x10;
  if (d.size() < kSectorSize) {
    return false;
  }
  const std::size_t total = static_cast<std::size_t>(d[0] << 16 | d[1] << 8 | d[2]);
  return total == d.size() / kSectorSize && d[3] == kSectorsPerTrack &&
         (d[kFormat + 1] << 8 | d[kFormat + 2]) == kSectorsPerTrack && (d[kFormat] & 1) != 0;
}

} // namespace

bool is_vdk(std::span<const std::uint8_t> d) {
  return d.size() >= 12 && d[0] == 'd' && d[1] == 'k' && (d[2] | (d[3] << 8)) >= 12;
}

FluxDisk flux_from_vdk(std::span<const std::uint8_t> d) {
  if (!is_vdk(d)) {
    throw DiskFormatError("not a VDK image");
  }
  if ((d[11] & 7) != 0) {
    throw DiskFormatError("compressed VDK images aren't supported");
  }
  Geometry g;
  g.cylinders = d[8];
  g.heads = d[9] == 0 ? 1 : d[9];
  const std::size_t header = static_cast<std::size_t>(d[2] | (d[3] << 8));
  if (g.cylinders == 0 || g.heads > 2 || header > d.size()) {
    throw DiskFormatError("the VDK header is damaged");
  }
  auto disk = build(d, header, g);
  disk.write_protected = (d[10] & 1) != 0;
  return disk;
}

std::vector<std::uint8_t> vdk_from_flux(const FluxDisk& disk) {
  const int heads = std::max(1, std::min(2, disk.sides()));
  std::vector<std::uint8_t> out = {'d', 'k', 12, 0, 0x10, 0x10, 'X', 0, static_cast<std::uint8_t>(disk.cylinders()),
                                   static_cast<std::uint8_t>(heads), 0, 0};
  const auto body = sectors_of(disk, 18, 256, 1);
  out.insert(out.end(), body.begin(), body.end());
  return out;
}

bool is_jvc_size(std::span<const std::uint8_t> d) {
  const std::size_t header = d.size() % 256;
  const std::size_t body = d.size() - header;
  return body >= 18 * 256 && (header == 0 || (header <= 5 && d[0] != 0));
}

FluxDisk flux_from_jvc(std::span<const std::uint8_t> d) {
  Geometry g;
  const std::size_t header = d.size() % 256;
  if (header > 0) {
    g.sectors = d[0];
    if (header >= 2) g.heads = d[1];
    if (header >= 3) g.size_code = d[2] & 3;
    if (header >= 4) g.first = d[3];
    if (header >= 5) g.attr = d[4] != 0 ? 1 : 0;
  }
  const std::size_t body = d.size() - header;
  const auto bytes_per_sector = static_cast<std::size_t>((128 << g.size_code) + g.attr);
  if (g.sectors <= 0 || g.heads <= 0 || g.heads > 2) {
    throw DiskFormatError("the JVC header is damaged");
  }
  auto per_cyl = static_cast<std::size_t>(g.sectors) * bytes_per_sector * static_cast<std::size_t>(g.heads);
  g.cylinders = static_cast<int>(body / per_cyl);
  if (header == 0 && g.heads == 1 && g.sectors == 18 && g.size_code == 1) {
    // headerless: 80 single-sided tracks or 40 double-sided? DragonDOS's directory (track 20, sector 1) gives
    // the tracks (&FC) and the sectors a cylinder (&FD: 36 for two sides).
    const std::size_t ds_dir = 20 * 36 * 256;
    const bool dir_says_ds = body >= ds_dir + 256 && d[ds_dir + 0xFD] == 36 && d[ds_dir + 0xFC] == (body / (36 * 256));
    if (dir_says_ds || os9_says_two_sides(d) || g.cylinders >= 88) {
      g.heads = 2;
      per_cyl *= 2;
      g.cylinders = static_cast<int>(body / per_cyl);
    }
  }
  if (body % per_cyl >= bytes_per_sector) {
    ++g.cylinders;  // a partial track at the end
  }
  if (g.cylinders <= 0) {
    throw DiskFormatError("the JVC image is too small");
  }
  return build(d, header, g);
}

std::vector<std::uint8_t> jvc_from_flux(const FluxDisk& disk) {
  // headerless when it is the default geometry and single-sided; else a two-byte header (18 sectors, the sides)
  std::vector<std::uint8_t> out;
  if (disk.sides() > 1) {
    out = {18, 2};
  }
  const auto body = sectors_of(disk, 18, 256, 1);
  out.insert(out.end(), body.begin(), body.end());
  return out;
}

} // namespace vitrine::devices
