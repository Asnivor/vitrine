// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/cgd/cgd.h"

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <cstddef>
#include <utility>
#include <vector>

namespace vitrine::devices {

namespace {

// The Colour Genie's own .cgd container: an 80-byte header whose first four little-endian words
// are the geometry (tracks, sides, 18 sectors, 256 bytes), four sectors of reserved header area,
// then the sectors track by track in sector-ID order (cylinder by cylinder, side 0 then side 1)
// and trailing padding. The directory is on the middle track, whose sectors carry a deleted data
// mark as in MAME's cgenie_dsk.cpp.
bool read_cgd_header(std::span<const std::uint8_t> data, int& tracks, int& sides) {
  if (data.size() < 80) {
    return false;
  }
  auto word = [&](std::size_t at) {
    return static_cast<std::uint32_t>(data[at]) | (static_cast<std::uint32_t>(data[at + 1]) << 8) |
           (static_cast<std::uint32_t>(data[at + 2]) << 16) | (static_cast<std::uint32_t>(data[at + 3]) << 24);
  };
  const auto t = word(0), h = word(4), sec = word(8), size = word(12);
  if (t < 35 || t > 85 || h < 1 || h > 2 || sec != 18 || size != 256) {
    return false;
  }
  const auto need = 80u + 4u * 256u + static_cast<std::size_t>(t) * h * 18u * 256u;
  if (data.size() < need) {
    return false;
  }
  tracks = static_cast<int>(t);
  sides = static_cast<int>(h);
  return true;
}

} // namespace

bool is_cgd(std::span<const std::uint8_t> data) {
  int tracks = 0, sides = 0;
  return read_cgd_header(data, tracks, sides);
}

FluxDisk flux_from_cgd(std::span<const std::uint8_t> data) {
  int header_tracks = 0, sides = 0;
  if (!read_cgd_header(data, header_tracks, sides)) {
    throw DiskFormatError("Not a Colour Genie .cgd disk image");
  }
  // The files carry every sector of the formatted disk, sometimes with extra sectors at the end.
  // The geometry's own track count is a lower bound; the payload can hold more tracks (the
  // directory track is 21 on a single-sided disk and 41 on a double-sided one).
  const int sectors = 18;
  // The image's first 80 bytes are the header; four sectors of reserved header area follow it before
  // track 0's first sector.
  constexpr std::size_t kBase = 80 + 4 * 256;
  const auto chunks = data.size() > kBase ? (data.size() - kBase) / 256 : 0;
  const int payload_tracks = static_cast<int>(chunks / (static_cast<std::size_t>(sectors) * sides));
  const int tracks = std::max(header_tracks, payload_tracks);
  FluxDisk disk;
  disk.declare_geometry(tracks, sides);
  const int directory_track = header_tracks / 2 + 1;
  for (int cyl = 0; cyl < tracks; ++cyl) {
    for (int head = 0; head < sides; ++head) {
      std::vector<TrackSector> secs;
      secs.reserve(sectors);
      for (int i = 0; i < sectors; ++i) {
        TrackSector ts;
        ts.c = static_cast<std::uint8_t>(cyl);
        ts.h = static_cast<std::uint8_t>(head);
        ts.r = static_cast<std::uint8_t>(i);
        ts.n = 1;
        const auto chunk = (static_cast<std::size_t>(cyl) * sides + head) * sectors + i;
        ts.data.assign(256, 0xE5);
        if (kBase + (chunk + 1) * 256 <= data.size()) {
          std::copy_n(data.begin() + static_cast<std::ptrdiff_t>(kBase + chunk * 256), 256, ts.data.begin());
        }
        ts.deleted = cyl == directory_track;
        secs.push_back(std::move(ts));
      }
      disk.set_track(cyl, head, mfm_format::build_standard_track(secs, 21));
    }
  }
  return disk;
}

} // namespace vitrine::devices
