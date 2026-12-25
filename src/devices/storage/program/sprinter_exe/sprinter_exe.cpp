// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/sprinter_exe/sprinter_exe.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <stdexcept>

namespace vitrine::devices {
namespace {

// The 720K format of DOS 3.2 on.
constexpr std::size_t kSector = 512;
constexpr std::size_t kSectors = 1440;
constexpr std::size_t kSectorsPerCluster = 2;
constexpr std::size_t kCluster = kSectorsPerCluster * kSector;
constexpr std::size_t kFatSectors = 3;
constexpr std::size_t kRootEntries = 112;
constexpr std::size_t kRootStart = 1 + 2 * kFatSectors;
constexpr std::size_t kDataStart = kRootStart + kRootEntries * 32 / kSector;
constexpr std::size_t kClusters = (kSectors - kDataStart) / kSectorsPerCluster;
constexpr std::uint8_t kMedia = 0xF9;
constexpr unsigned kLast = 0xFFF;

constexpr std::array<std::uint8_t, 30> kBootSector{
    0xEB, 0x3C, 0x90, 'V',  'I',  'T',  'R',  'I',  'N',  'E', ' ', // a jump, and who made it
    0x00, 0x02,                                                    // bytes a sector
    kSectorsPerCluster, 0x01, 0x00, 0x02,                          // reserved sectors, tables
    kRootEntries, 0x00, 0xA0, 0x05, kMedia,                        // root entries, sectors, kind of disk
    kFatSectors, 0x00, 0x09, 0x00, 0x02, 0x00, 0x00, 0x00};        // sectors a table, a track; heads; hidden sectors

void set_fat(std::span<std::uint8_t> table, std::size_t cluster, unsigned value) {
  const std::size_t at = cluster * 3 / 2;
  if (cluster % 2 == 0) {
    table[at] = static_cast<std::uint8_t>(value & 0xFF);
    table[at + 1] = static_cast<std::uint8_t>((table[at + 1] & 0xF0) | (value >> 8 & 0x0F));
  } else {
    table[at] = static_cast<std::uint8_t>((table[at] & 0x0F) | (value << 4 & 0xF0));
    table[at + 1] = static_cast<std::uint8_t>(value >> 4 & 0xFF);
  }
}

} // namespace

bool is_sprinter_exe(std::span<const std::uint8_t> data) {
  constexpr std::size_t kHeader = 0x16;
  if (data.size() < kHeader || data[0] != 'E' || data[1] != 'X' || data[2] != 'E') {
    return false;
  }
  const std::size_t code = data[4] | static_cast<std::size_t>(data[5]) << 8 | static_cast<std::size_t>(data[6]) << 16;
  return code >= kHeader && code < data.size();
}

std::string sprinter_exe_name(std::string_view name) {
  constexpr std::size_t kLongest = 8;
  if (const std::size_t slash = name.find_last_of("/\\"); slash != std::string_view::npos) {
    name.remove_prefix(slash + 1);
  }
  if (const std::size_t dot = name.rfind('.'); dot != std::string_view::npos) {
    name = name.substr(0, dot);
  }
  std::string out;
  for (const char letter : name) {
    const bool small = letter >= 'a' && letter <= 'z';
    if (letter == '(' || out.size() == kLongest) {
      break; // what TOSEC puts after a title
    }
    if (small || (letter >= 'A' && letter <= 'Z') || (letter >= '0' && letter <= '9') || letter == '_') {
      out += small ? static_cast<char>(letter - 'a' + 'A') : letter;
    }
  }
  return (out.empty() ? "PROGRAM" : out) + ".EXE";
}

std::vector<std::uint8_t> disk_with_sprinter_exe(std::span<const std::uint8_t> program, std::string_view name) {
  const std::size_t clusters = (program.size() + kCluster - 1) / kCluster;
  if (clusters == 0 || clusters > kClusters) {
    throw std::runtime_error("This program doesn't fit on a floppy disk.");
  }
  std::vector<std::uint8_t> disk(kSectors * kSector);
  std::ranges::copy(kBootSector, disk.begin());
  disk[kSector - 2] = 0x55;
  disk[kSector - 1] = 0xAA;

  for (std::size_t copy = 0; copy < 2; ++copy) {
    const auto table = std::span(disk).subspan((1 + copy * kFatSectors) * kSector, kFatSectors * kSector);
    set_fat(table, 0, 0xF00 | kMedia);
    set_fat(table, 1, kLast);
    for (std::size_t index = 0; index < clusters; ++index) {
      set_fat(table, 2 + index, index + 1 < clusters ? static_cast<unsigned>(3 + index) : kLast);
    }
  }

  const auto entry = std::span(disk).subspan(kRootStart * kSector, 32);
  std::ranges::fill(entry.first(11), std::uint8_t{' '});
  const std::string file = sprinter_exe_name(name);
  std::copy(file.begin(), file.end() - 4, entry.begin());
  std::copy(file.end() - 3, file.end(), entry.begin() + 8);
  entry[11] = 0x20;                    // the archive attribute
  entry[24] = 0x21;                    // 1 January 1980
  entry[26] = 2;                       // its first cluster
  for (std::size_t byte = 0; byte < 4; ++byte) {
    entry[28 + byte] = static_cast<std::uint8_t>(program.size() >> (8 * byte) & 0xFF);
  }
  std::ranges::copy(program, disk.begin() + static_cast<std::ptrdiff_t>(kDataStart * kSector));
  return disk;
}

} // namespace vitrine::devices
