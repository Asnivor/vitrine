// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/pc/fat12_disk.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <set>

namespace vitrine::devices {

namespace {

constexpr std::size_t kSector = 512;
constexpr std::size_t kSectors = 1440;
constexpr std::size_t kCluster = 1024;
constexpr std::size_t kFatSectors = 3;
constexpr std::size_t kRootEntries = 112;
constexpr std::size_t kEntry = 32;
constexpr std::size_t kFirstFat = kSector;
constexpr std::size_t kRoot = kFirstFat + 2 * kFatSectors * kSector;
constexpr std::size_t kData = kRoot + kRootEntries * kEntry;
constexpr std::size_t kClusters = (kSectors * kSector - kData) / kCluster;
constexpr std::uint8_t kMedia = 0xF9;
constexpr std::uint16_t kLast = 0xFFF;
constexpr std::uint16_t kDate = (5 << 9) | (1 << 5) | 1; // 1 January 1985

void put16(std::span<std::uint8_t> at, std::size_t value) {
  at[0] = static_cast<std::uint8_t>(value);
  at[1] = static_cast<std::uint8_t>(value >> 8);
}

void put_link(std::span<std::uint8_t> fat, std::size_t cluster, std::uint16_t value) {
  const auto at = cluster * 3 / 2;
  if (cluster % 2 == 0) {
    fat[at] = static_cast<std::uint8_t>(value);
    fat[at + 1] = static_cast<std::uint8_t>((fat[at + 1] & 0xF0) | (value >> 8));
  } else {
    fat[at] = static_cast<std::uint8_t>((fat[at] & 0x0F) | (value << 4));
    fat[at + 1] = static_cast<std::uint8_t>(value >> 4);
  }
}

std::string part(std::string_view text, std::size_t length) {
  constexpr std::string_view kAllowed = "$%'-_@~`!(){}^#&";
  std::string out;
  for (const char c : text) {
    const char upper = c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
    const bool plain = (upper >= 'A' && upper <= 'Z') || (upper >= '0' && upper <= '9');
    if ((plain || kAllowed.find(upper) != std::string_view::npos) && out.size() < length) {
      out.push_back(upper);
    }
  }
  return out;
}

void boot_sector(std::span<std::uint8_t> sector) {
  constexpr std::array<std::uint8_t, 11> kStart{0xEB, 0xFE, 0x90, 'V', 'I', 'T', 'R', 'I', 'N', 'E', ' '};
  std::ranges::copy(kStart, sector.begin());
  put16(sector.subspan(11), kSector);
  sector[13] = kCluster / kSector;
  put16(sector.subspan(14), 1); // the boot sector, before the first table
  sector[16] = 2;
  put16(sector.subspan(17), kRootEntries);
  put16(sector.subspan(19), kSectors);
  sector[21] = kMedia;
  put16(sector.subspan(22), kFatSectors);
  put16(sector.subspan(24), 9);
  put16(sector.subspan(26), 2);
  sector[510] = 0x55;
  sector[511] = 0xAA;
}

} // namespace

std::string fat12_name(std::string_view name) {
  const auto dot = name.rfind('.');
  auto stem = name.substr(0, dot);
  if (const auto bracket = stem.find_first_of("(["); stem.size() > 8 && bracket != std::string_view::npos && bracket > 0) {
    stem = stem.substr(0, bracket);
  }
  auto out = part(stem, 8);
  if (out.empty()) {
    out = "FILE";
  }
  if (dot != std::string_view::npos) {
    if (const auto extension = part(name.substr(dot + 1), 3); !extension.empty()) {
      out += "." + extension;
    }
  }
  return out;
}

std::optional<std::vector<std::uint8_t>> make_fat12_720k(std::span<const Fat12File> files) {
  std::vector<std::uint8_t> disk(kSectors * kSector);
  if (files.size() > kRootEntries) {
    return std::nullopt;
  }
  const std::span<std::uint8_t> all(disk);
  boot_sector(all.first(kSector));
  const auto fat = all.subspan(kFirstFat, kFatSectors * kSector);
  put_link(fat, 0, 0xF00 | kMedia);
  put_link(fat, 1, kLast);

  std::size_t next = 2;
  auto entry = all.subspan(kRoot);
  std::set<std::string> names;
  for (const auto& file : files) {
    const auto name = fat12_name(file.name);
    const auto clusters = (file.data.size() + kCluster - 1) / kCluster;
    if (next + clusters > kClusters + 2 || !names.insert(name).second) {
      return std::nullopt;
    }
    const auto dot = name.rfind('.');
    std::fill_n(entry.begin(), 11, std::uint8_t{' '});
    std::ranges::copy(name.substr(0, dot), entry.begin());
    if (dot != std::string::npos) {
      std::ranges::copy(name.substr(dot + 1), entry.begin() + 8);
    }
    entry[11] = 0x20;
    put16(entry.subspan(24), kDate);
    put16(entry.subspan(26), clusters == 0 ? 0 : next);
    put16(entry.subspan(28), file.data.size());
    put16(entry.subspan(30), file.data.size() >> 16);
    entry = entry.subspan(kEntry);

    std::ranges::copy(file.data, all.subspan(kData + (next - 2) * kCluster).begin());
    for (std::size_t i = 0; i < clusters; ++i, ++next) {
      put_link(fat, next, i + 1 == clusters ? kLast : static_cast<std::uint16_t>(next + 1));
    }
  }
  std::ranges::copy(fat, all.subspan(kFirstFat + fat.size()).begin());
  return disk;
}

} // namespace vitrine::devices
