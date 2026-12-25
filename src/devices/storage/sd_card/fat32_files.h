// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/hard_disk/disk_image.h"

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// A file's bytes from a card's first FAT32 partition, or from a card that is one. The path has "/" between its names,
// long or short, in capitals or not. Empty if the file isn't there or is longer than `most`.
[[nodiscard]] std::vector<std::uint8_t> read_fat32_file(const DiskImage& card, std::string_view path, std::size_t most);

} // namespace vitrine::devices
