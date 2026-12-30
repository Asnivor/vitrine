// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/lib/formats/vt_dsk.cpp (BSD-3-Clause, copyright-holder Olivier Galibert)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.

#include "devices/storage/floppy/formats/vtech/vtech_disk.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>

namespace vitrine::devices {

namespace {

constexpr std::array<std::uint8_t, 8> kHeaderMark = {0x80, 0x80, 0x80, 0x00, 0xFE, 0xE7, 0x18, 0xC3};
constexpr std::array<std::uint8_t, 8> kDataMark = {0x80, 0x80, 0x80, 0x00, 0xC3, 0x18, 0xE7, 0xFE};

std::size_t find_mark(std::span<const std::uint8_t> image, std::span<const std::uint8_t> mark, std::size_t from) {
  if (from >= image.size())
    return std::string::npos;
  const auto it = std::search(image.begin() + static_cast<std::ptrdiff_t>(from), image.end(), mark.begin(), mark.end());
  return it == image.end() ? std::string::npos : static_cast<std::size_t>(it - image.begin());
}

} // namespace

bool is_vtech_disk(std::span<const std::uint8_t> image) {
  return find_mark(image.first(std::min<std::size_t>(image.size(), 64)), kHeaderMark, 0) != std::string::npos;
}

std::vector<VtechSector> read_vtech_disk(std::span<const std::uint8_t> image) {
  std::vector<VtechSector> sectors;
  std::size_t at = 0;
  while (true) {
    const auto header = find_mark(image, kHeaderMark, at);
    if (header == std::string::npos) {
      break;
    }
    const std::size_t id = header + kHeaderMark.size();
    if (id + 3 > image.size()) {
      break;
    }
    const int track = image[id], sector = image[id + 1], check = image[id + 2];
    at = id + 3;
    if (check != ((track + sector) & 0xFF) || track >= kVtechTracks || sector >= kVtechSectors) {
      continue;
    }
    const auto data_mark = find_mark(image, kDataMark, at);
    if (data_mark == std::string::npos) {
      break;
    }
    const std::size_t start = data_mark + kDataMark.size();
    if (start + kVtechSectorBytes > image.size()) {
      break;
    }
    sectors.push_back({track, sector, image.subspan(start, kVtechSectorBytes)});
    at = start + kVtechSectorBytes + 2;
  }
  return sectors;
}

} // namespace vitrine::devices
