// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/mits_dsk/mits_dsk.h"

#include "devices/storage/floppy/controllers/mits_dcdd/mits_dcdd.h"
#include "devices/storage/floppy/formats/disk_formats.h"

namespace vitrine::devices {
namespace {

constexpr std::size_t kTrackSize = static_cast<std::size_t>(MitsDcdd::kSectors) * MitsDcdd::kSectorBytes;
constexpr std::size_t kImageSize = MitsDcdd::kTracks * kTrackSize;
constexpr std::size_t kLongerSize = 337'664;

} // namespace

bool is_mits_disk_size(std::size_t size) { return size == kImageSize || size == kLongerSize; }

bool is_mits_disk(std::span<const std::uint8_t> start) {
  constexpr std::uint8_t kSync = 0x80; // the bit a sector's data begins with, with the track's number under it
  return start.size() > kTrackSize && start[0] == kSync && start[kTrackSize] == (kSync | 1);
}

HardSectorDisk read_mits_dsk(std::span<const std::uint8_t> image) {
  if (!is_mits_disk_size(image.size())) {
    throw DiskFormatError("Not an Altair disk: it isn't 77 tracks of 32 sectors of 137 bytes");
  }
  return {MitsDcdd::kLayout, image};
}

std::vector<std::uint8_t> write_mits_dsk(const HardSectorDisk& disk) {
  return {disk.bytes().begin(), disk.bytes().end()};
}

} // namespace vitrine::devices
