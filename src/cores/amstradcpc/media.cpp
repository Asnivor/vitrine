// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/amstradcpc/media.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <stdexcept>

namespace vitrine::cores::cpc {

namespace {

void put(std::vector<std::uint8_t>& dst, std::size_t at, const std::string& s) {
  std::copy(s.begin(), s.end(), dst.begin() + static_cast<std::ptrdiff_t>(at));
}

} // namespace

// A DATA-format disc (40 tracks of nine 512-byte sectors &C1-&C9, 1K blocks, the directory in blocks 0
// and 1) holding the file, header and all, as AMSDOS stores it.
std::vector<std::uint8_t> amsdos_to_disk(std::span<const std::uint8_t> file) {
  constexpr int kSectorSize = 512, kSectorsPerTrack = 9, kTracks = 40, kFirstSectorId = 0xC1;
  constexpr int kBlockSize = 1024, kDirectoryBlocks = 2, kDirectoryEntries = 64;
  constexpr int kTrackData = kSectorsPerTrack * kSectorSize;
  constexpr int kTrackBlock = 256 + kTrackData;
  std::vector<std::uint8_t> image(256 + kTracks * kTrackBlock, 0);
  put(image, 0, "EXTENDED CPC DSK File\r\nDisk-Info\r\n");
  put(image, 0x22, "Vitrine AMSDOS");
  image[0x30] = kTracks;
  image[0x31] = 1;
  for (int t = 0; t < kTracks; ++t) {
    image[static_cast<std::size_t>(0x34 + t)] = kTrackBlock / 256;
  }
  std::vector<std::uint8_t> sectors(kTracks * kTrackData, 0);
  std::fill_n(sectors.begin(), kDirectoryBlocks * kBlockSize, std::uint8_t{0xE5});
  const int blocks_needed = (static_cast<int>(file.size()) + kBlockSize - 1) / kBlockSize;
  if (blocks_needed > kTracks * kTrackData / kBlockSize - kDirectoryBlocks) {
    throw std::runtime_error("the file is too large for a DATA-format disc");
  }
  std::copy(file.begin(), file.end(), sectors.begin() + kDirectoryBlocks * kBlockSize);
  // the directory: an entry per 16K extent, each listing up to sixteen 1K blocks
  const auto [name, ext] = devices::amsdos_name_parts(file);
  int records = (static_cast<int>(file.size()) + 127) / 128;
  int block = kDirectoryBlocks;
  for (int extent = 0; records > 0 || extent == 0; ++extent) {
    const auto at = static_cast<std::size_t>(extent * 32);
    sectors[at] = 0;
    put(sectors, at + 1, name + ext);
    const int extent_records = std::min(records, 128);
    sectors[at + 12] = static_cast<std::uint8_t>(extent);
    sectors[at + 13] = 0;
    sectors[at + 14] = 0;
    sectors[at + 15] = static_cast<std::uint8_t>(extent_records);
    const int extent_blocks = (extent_records + 7) / 8;
    for (int b = 0; b < 16; ++b) {
      sectors[at + 16 + static_cast<std::size_t>(b)] = static_cast<std::uint8_t>(b < extent_blocks ? block + b : 0);
    }
    block += extent_blocks;
    records -= extent_records;
    if (extent >= kDirectoryEntries - 1) {
      break;
    }
  }
  for (int t = 0; t < kTracks; ++t) {
    const auto tib = static_cast<std::size_t>(256 + t * kTrackBlock);
    put(image, tib, "Track-Info\r\n");
    image[tib + 0x10] = static_cast<std::uint8_t>(t);
    image[tib + 0x11] = 0;
    image[tib + 0x14] = 2;  // 512-byte sectors
    image[tib + 0x15] = kSectorsPerTrack;
    image[tib + 0x16] = 0x4E;  // gap 3
    image[tib + 0x17] = 0xE5;  // filler
    for (int s = 0; s < kSectorsPerTrack; ++s) {
      const auto info = tib + 0x18 + static_cast<std::size_t>(s) * 8;
      image[info] = static_cast<std::uint8_t>(t);
      image[info + 1] = 0;
      image[info + 2] = static_cast<std::uint8_t>(kFirstSectorId + s);
      image[info + 3] = 2;
      image[info + 6] = kSectorSize & 0xFF;
      image[info + 7] = kSectorSize >> 8;
    }
    std::copy_n(sectors.begin() + t * kTrackData, kTrackData, image.begin() + static_cast<std::ptrdiff_t>(tib + 256));
  }
  return image;
}

} // namespace vitrine::cores::cpc
