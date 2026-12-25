// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/sd_card/fat32_files.h"

#include "devices/storage/sd_card/fat_volume.h"

namespace vitrine::devices {

std::vector<std::uint8_t> read_fat32_file(const DiskImage& card, std::string_view path, std::size_t most) {
  const FatVolume volume(card);
  const auto file = volume.find(path);
  if (!file || file->folder() || file->size > most) {
    return {};
  }
  std::vector<std::uint8_t> bytes(file->size);
  if (volume.read(*file, 0, bytes) < bytes.size()) {
    return {};
  }
  return bytes;
}

} // namespace vitrine::devices
