// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/amstradcpc/media.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <stdexcept>

namespace vitrine::cores::cpc {

namespace {

constexpr std::size_t kBankSize = 0x4000;
constexpr int kMaxBanks = 32;

std::uint32_t le32(std::span<const std::uint8_t> d, std::size_t at) {
  return d[at] | (d[at + 1] << 8) | (d[at + 2] << 16) | (static_cast<std::uint32_t>(d[at + 3]) << 24);
}

} // namespace

bool is_cpr(std::span<const std::uint8_t> d) {
  return d.size() >= 12 && std::memcmp(d.data(), "RIFF", 4) == 0 && std::memcmp(d.data() + 8, "AMS!", 4) == 0;
}

bool is_raw_cartridge(std::span<const std::uint8_t> d) {
  return d.size() >= kBankSize && d.size() % kBankSize == 0 && d.size() <= kBankSize * kMaxBanks;
}

CartridgeBanks read_cartridge(std::span<const std::uint8_t> d) {
  CartridgeBanks banks;
  if (is_cpr(d)) {
    // The RIFF length covers everything after itself; trust the file's own length where it overruns.
    const std::size_t end = std::min<std::size_t>(le32(d, 4) + 8ull, d.size());
    std::size_t pos = 12;
    while (pos + 8 <= end) {
      const std::string id(reinterpret_cast<const char*>(d.data() + pos), 4);
      const std::size_t size = le32(d, pos + 4);
      pos += 8;
      if (pos + size > end) {
        throw std::runtime_error("cartridge chunk '" + id + "' runs past the end of the file");
      }
      if ((id[0] == 'c' || id[0] == 'C') && (id[1] == 'b' || id[1] == 'B') && std::isdigit(static_cast<unsigned char>(id[2])) &&
          std::isdigit(static_cast<unsigned char>(id[3]))) {
        const int slot = (id[2] - '0') * 10 + (id[3] - '0');
        if (slot < kMaxBanks) {
          // shorter than 16K is legal: the rest of the ROM is unprogrammed and floats high
          if (size > kBankSize) {
            throw std::runtime_error("cartridge bank " + std::to_string(slot) + " is larger than 16K");
          }
          std::vector<std::uint8_t> bank(kBankSize, 0xFF);
          std::copy_n(d.begin() + static_cast<std::ptrdiff_t>(pos), size, bank.begin());
          banks[static_cast<std::size_t>(slot)] = std::move(bank);
        }
      }
      pos += size + (size & 1);  // RIFF pads odd-sized chunks
    }
  } else if (is_raw_cartridge(d)) {
    for (std::size_t slot = 0; slot < d.size() / kBankSize; ++slot) {
      banks[slot].assign(d.begin() + static_cast<std::ptrdiff_t>(slot * kBankSize),
                         d.begin() + static_cast<std::ptrdiff_t>((slot + 1) * kBankSize));
    }
  } else {
    throw std::runtime_error("not an Amstrad Plus cartridge (a RIFF/AMS! .cpr, or a .bin of whole 16K banks)");
  }
  if (banks[0].empty()) {
    throw std::runtime_error("the cartridge has no bank 0, which is the lower ROM at reset: nothing to execute");
  }
  return banks;
}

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

// A type byte of 0-2 (foreground, background, extension) and a name table at &C000+ whose first name is
// printable and ends with bit 7 set.
bool is_expansion_rom(std::span<const std::uint8_t> d) {
  if (d.size() < 0x100 || d.size() > kBankSize || (d[0] & 0x7F) > 2) {
    return false;
  }
  const int table = d[4] | (d[5] << 8);
  if (table < 0xC000 || table - 0xC000 >= static_cast<int>(d.size())) {
    return false;
  }
  return !expansion_rom_name(d).empty();
}

std::string expansion_rom_name(std::span<const std::uint8_t> d) {
  if (d.size() < 6) {
    return {};
  }
  const int at = (d[4] | (d[5] << 8)) - 0xC000;
  std::string s;
  for (int i = 0; i < 16 && at + i < static_cast<int>(d.size()) && at + i >= 0; ++i) {
    const int c = d[static_cast<std::size_t>(at + i)];
    const char ch = static_cast<char>(c & 0x7F);
    if (ch < ' ' || ch > '~') {
      return {};
    }
    s += ch;
    if ((c & 0x80) != 0) {
      return s;
    }
  }
  return {};
}

} // namespace vitrine::cores::cpc
