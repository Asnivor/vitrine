// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Writing a disk back as a plain sector image without losing anything quietly: what was written is read again and
// compared with the disk.

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/fm_format.h"

#include <algorithm>
#include <iterator>
#include <tuple>

namespace vitrine::devices {

namespace {

// A track's sectors, by number. (Not by the order they pass the head, nor by the cylinder and side in their headers:
// no plain image keeps those, and ordinary disks differ in them.)
std::vector<DecodedSector> sectors_on(const FluxDisk& disk, int cylinder, int side) {
  const auto track = disk.track(cylinder, side);
  if (!track) {
    return {};
  }
  WeakBitRng rng;
  auto sectors = mfm_format::decode_sectors(*track, rng);
  auto fm = fm_format::decode_sectors(*track, rng);
  std::ranges::move(fm, std::back_inserter(sectors));
  std::ranges::sort(sectors, {}, [](const DecodedSector& s) { return std::tuple(s.r, s.n); });
  return sectors;
}

bool has_fm_sectors(const FluxDisk& disk) {
  WeakBitRng rng;
  for (int c = 0; c < disk.cylinders(); ++c) {
    for (int h = 0; h < disk.sides(); ++h) {
      const auto track = disk.track(c, h);
      if (track && !fm_format::decode_sectors(*track, rng).empty()) {
        return true;
      }
    }
  }
  return false;
}

bool same_sector(const DecodedSector& a, const DecodedSector& b) {
  return a.r == b.r && a.n == b.n && a.has_data == b.has_data && a.id_crc_ok == b.id_crc_ok &&
         a.data_crc_ok == b.data_crc_ok && a.deleted == b.deleted && a.data == b.data;
}

} // namespace

bool holds_the_disk(const FluxDisk& written, const FluxDisk& disk) {
  for (int c = 0; c < disk.cylinders(); ++c) {
    for (int h = 0; h < disk.sides(); ++h) {
      const auto sectors = sectors_on(disk, c, h);
      // an unformatted track comes back formatted: nothing was on it to lose
      if (!sectors.empty() && !std::ranges::equal(sectors, sectors_on(written, c, h), same_sector)) {
        return false;
      }
    }
  }
  return true;
}

WrittenDisk checked_disk(const FluxDisk& disk, std::vector<std::uint8_t> image, std::string extension,
                         const DiskReader& read) {
  bool held = false;
  try {
    held = holds_the_disk(read(image), disk);
  } catch (const DiskFormatError&) {
    // not even an image its own reader takes
  }
  if (held) {
    return {std::move(image), std::move(extension), false, {}};
  }
  std::string kind = extension;
  std::ranges::transform(kind, kind.begin(),
                         [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c; });
  if (has_fm_sectors(disk)) { // the Extended DSK writer has MFM only
    return {{},
            std::move(extension),
            false,
            "not saved: this disk has sectors a " + kind + " file can't hold (they are kept in savestates)"};
  }
  return {edsk_from_flux(disk), "dsk", true, "saved as an Extended DSK: it has sectors a " + kind + " file can't hold"};
}

} // namespace vitrine::devices
