// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/amstradcpc/media.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <stdexcept>

namespace vitrine::cores::cpc {

// The header's checksum (bytes 0-66 summed, at 67-68) and a printable name.
bool amsdos_has_header(std::span<const std::uint8_t> d) {
  if (d.size() < 128) {
    return false;
  }
  int sum = 0;
  for (std::size_t i = 0; i <= 66; ++i) {
    sum += d[i];
  }
  if ((sum & 0xFFFF) != (d[67] | (d[68] << 8))) {
    return false;
  }
  bool named = false;  // an all-zero block checksums too; a real header has a name
  for (std::size_t i = 1; i <= 8; ++i) {
    named |= d[i] > 0x20 && d[i] < 0x7F;
  }
  return named;
}

namespace {

// The 8.3 name, padded, from the header's eleven characters. Some tools store "NAME.EXT" with the dot.
std::pair<std::string, std::string> name_and_extension(std::span<const std::uint8_t> d) {
  std::string all;
  for (std::size_t i = 0; i < 11; ++i) {
    const auto c = d[1 + i];
    all += c > 0x20 && c < 0x7F ? static_cast<char>(std::toupper(c)) : ' ';
  }
  const auto dot = all.find('.');
  if (dot == std::string::npos || dot > 8) {
    return {all.substr(0, 8), all.substr(8, 3)};
  }
  std::string name = all.substr(0, dot);
  while (!name.empty() && name.back() == ' ') {
    name.pop_back();
  }
  std::string ext;
  for (const char c : all.substr(dot + 1)) {
    if (c != '.' && c != ' ') {
      ext += c;
    }
  }
  name.resize(8, ' ');
  ext.resize(3, ' ');
  return {name, ext};
}

std::string trimmed(std::string s) {
  while (!s.empty() && s.back() == ' ') {
    s.pop_back();
  }
  return s;
}

void put(std::vector<std::uint8_t>& dst, std::size_t at, const std::string& s) {
  std::copy(s.begin(), s.end(), dst.begin() + static_cast<std::ptrdiff_t>(at));
}

} // namespace

std::string amsdos_name(std::span<const std::uint8_t> d) {
  const auto [name, ext] = name_and_extension(d);
  const auto n = trimmed(name), x = trimmed(ext);
  return x.empty() ? n : n + "." + x;
}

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
  const auto [name, ext] = name_and_extension(file);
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
