// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/d81/d81.h"

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

constexpr int kTracks = 80;
constexpr int kLogical = 40;  // 256-byte sectors a track
constexpr std::size_t kSize = static_cast<std::size_t>(kTracks) * kLogical * 256;

// The first logical sector (counted from the start of the image) held by a cylinder's side byte.
std::size_t first_logical(int cylinder, int side_byte) {
  return (static_cast<std::size_t>(cylinder) * 2 + static_cast<std::size_t>(side_byte)) * 20;
}

} // namespace

bool is_d81(std::span<const std::uint8_t> data) {
  return data.size() == kSize || data.size() == kSize + static_cast<std::size_t>(kTracks) * kLogical;
}

FluxDisk load_d81(std::span<const std::uint8_t> data) {
  FluxDisk disk;
  for (int c = 0; c < kTracks; ++c) {
    for (int head = 0; head < 2; ++head) {
      const int side_byte = head ^ 1;
      std::vector<TrackSector> secs;
      for (int r = 1; r <= 10; ++r) {
        TrackSector s;
        s.c = static_cast<std::uint8_t>(c);
        s.h = static_cast<std::uint8_t>(side_byte);
        s.r = static_cast<std::uint8_t>(r);
        s.n = 2;
        const std::size_t at = (first_logical(c, side_byte) + static_cast<std::size_t>(r - 1) * 2) * 256;
        s.data.assign(512, 0);
        if (at < data.size()) {
          std::copy_n(data.begin() + static_cast<std::ptrdiff_t>(at), std::min<std::size_t>(512, data.size() - at),
                      s.data.begin());
        }
        secs.push_back(std::move(s));
      }
      disk.set_track(c, head, mfm_format::build_standard_track(secs, 35));
    }
  }
  return disk;
}

std::vector<std::uint8_t> to_d81(const FluxDisk& disk) {
  std::vector<std::uint8_t> out(kSize, 0);
  WeakBitRng rng{0};
  for (int c = 0; c < std::min(kTracks, disk.cylinders()); ++c) {
    for (int head = 0; head < 2; ++head) {
      const auto track = disk.track(c, head);
      if (!track) {
        continue;
      }
      for (const auto& s : mfm_format::decode_sectors(*track, rng)) {
        if (!s.has_data || s.r < 1 || s.r > 10 || s.c != c || s.h > 1 || s.data.size() < 512) {
          continue;
        }
        const std::size_t at = (first_logical(c, s.h) + static_cast<std::size_t>(s.r - 1) * 2) * 256;
        std::copy_n(s.data.begin(), 512, out.begin() + static_cast<std::ptrdiff_t>(at));
      }
    }
  }
  return out;
}

std::vector<std::string> disk_extensions_1581() { return with_flux_extensions({"d81"}); }

FluxDisk load_1581_disk(std::span<const std::uint8_t> data, std::string_view name) {
  if (is_flux_image(data)) {
    return load_disk_image(data);
  }
  if (!is_d81(data)) {
    throw DiskFormatError(std::string(name) + " is not a disk image the 1581 reads (D81, or a flux image)");
  }
  return load_d81(data);
}

std::optional<emu::MediaBay::Written> written_1581_disk(const FluxDisk& disk, std::string_view name) {
  if (disk.captured) {
    return written_capture(disk, name);
  }
  return checked_disk(disk, to_d81(disk), "d81", load_d81);
}

} // namespace vitrine::devices
