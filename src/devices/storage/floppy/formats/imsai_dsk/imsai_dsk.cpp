// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/imsai_dsk/imsai_dsk.h"

#include "devices/storage/floppy/controllers/imsai_fif/imsai_fif.h"
#include "devices/storage/floppy/formats/disk_formats.h"

namespace vitrine::devices {

HardSectorDisk read_imsai_dsk(std::span<const std::uint8_t> image) {
  if (image.size() != kImsaiDiskSize) {
    throw DiskFormatError("Not an IMSAI disk: it isn't 77 tracks of 26 sectors of 128 bytes");
  }
  return {ImsaiFif::kLayout, image};
}

std::vector<std::uint8_t> write_imsai_dsk(const HardSectorDisk& disk) {
  return {disk.bytes().begin(), disk.bytes().end()};
}

} // namespace vitrine::devices
