// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/sd_card/fat32_files.h"

#include <algorithm>
#include <optional>
#include <span>
#include <string>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr std::size_t kEntry = 32;
constexpr std::size_t kLongestFolder = 0x200000; // 65,536 entries, as many as there may be
constexpr std::uint32_t kFirstCluster = 2;
constexpr std::uint32_t kChainEnd = 0x0FFFFFF8;

constexpr int kLongName = 0x0F;
constexpr int kVolumeLabel = 0x08;
constexpr int kFolder = 0x10;
constexpr int kDeleted = 0xE5;

std::uint32_t word(std::span<const std::uint8_t> data, std::size_t at) {
  return data[at] | (static_cast<std::uint32_t>(data[at + 1]) << 8);
}
std::uint32_t double_word(std::span<const std::uint8_t> data, std::size_t at) {
  return word(data, at) | (word(data, at + 2) << 16);
}

char upper(char letter) { return letter >= 'a' && letter <= 'z' ? static_cast<char>(letter - 'a' + 'A') : letter; }

bool same_name(std::string_view first, std::string_view second) {
  return std::ranges::equal(first, second, {}, upper, upper);
}

struct Entry {
  std::uint32_t cluster = 0;
  std::uint32_t size = 0;
  bool folder = false;
};

class Volume {
public:
  explicit Volume(const DiskImage& card) : card_(card) {
    constexpr std::size_t kFirstPartition = 446;
    DiskImage::Sector sector{};
    if (!card_.read(0, sector)) {
      return;
    }
    if (!describe(sector, 0)) {
      const std::uint32_t start = double_word(sector, kFirstPartition + 8);
      if (start != 0 && card_.read(start, sector)) {
        describe(sector, start);
      }
    }
  }

  [[nodiscard]] bool good() const { return sectors_per_cluster_ != 0; }
  [[nodiscard]] Entry root() const { return {root_, 0, true}; }

  // The bytes of a chain of clusters, up to `most` and the cluster that goes past it.
  [[nodiscard]] std::vector<std::uint8_t> read(std::uint32_t cluster, std::size_t most) const {
    std::vector<std::uint8_t> bytes;
    while (cluster >= kFirstCluster && cluster < kChainEnd && bytes.size() < most) {
      const std::uint64_t first = data_ + static_cast<std::uint64_t>(cluster - kFirstCluster) * sectors_per_cluster_;
      for (std::uint32_t index = 0; index < sectors_per_cluster_; ++index) {
        DiskImage::Sector sector{};
        if (!card_.read(first + index, sector)) {
          return bytes;
        }
        bytes.insert(bytes.end(), sector.begin(), sector.end());
      }
      cluster = next(cluster);
    }
    return bytes;
  }

  [[nodiscard]] std::optional<Entry> find(const Entry& folder, std::string_view name) const {
    const std::vector<std::uint8_t> entries = read(folder.cluster, kLongestFolder);
    std::string long_name;
    for (std::size_t at = 0; at + kEntry <= entries.size() && entries[at] != 0; at += kEntry) {
      const auto entry = std::span(entries).subspan(at, kEntry);
      const int attributes = entry[11];
      if (entry[0] != kDeleted && (attributes & 0x3F) == kLongName) {
        long_name.insert(0, long_part(entry)); // the last part comes first
        continue;
      }
      const std::string whole = std::exchange(long_name, {});
      if (entry[0] == kDeleted || (attributes & kVolumeLabel) != 0) {
        continue;
      }
      if (same_name(whole, name) || same_name(short_name(entry), name)) {
        return Entry{(word(entry, 20) << 16) | word(entry, 26), double_word(entry, 28), (attributes & kFolder) != 0};
      }
    }
    return std::nullopt;
  }

private:
  bool describe(std::span<const std::uint8_t> boot, std::uint32_t start) {
    const bool fat32 = word(boot, 510) == 0xAA55 && word(boot, 11) == DiskImage::kSectorBytes && word(boot, 22) == 0 &&
                       boot[13] != 0 && boot[16] != 0 && double_word(boot, 36) != 0;
    if (!fat32) {
      return false;
    }
    sectors_per_cluster_ = boot[13];
    table_ = start + word(boot, 14);
    data_ = static_cast<std::uint64_t>(table_) + static_cast<std::uint64_t>(boot[16]) * double_word(boot, 36);
    root_ = double_word(boot, 44);
    return true;
  }

  [[nodiscard]] std::uint32_t next(std::uint32_t cluster) const {
    constexpr std::uint32_t kLinks = DiskImage::kSectorBytes / 4;
    DiskImage::Sector sector{};
    if (!card_.read(static_cast<std::uint64_t>(table_) + cluster / kLinks, sector)) {
      return kChainEnd;
    }
    return double_word(sector, static_cast<std::size_t>(cluster % kLinks) * 4) & 0x0FFFFFFF;
  }

  // Thirteen letters of a long name; those outside ASCII become "?".
  static std::string long_part(std::span<const std::uint8_t> entry) {
    static constexpr std::size_t kPlaces[] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};
    std::string part;
    for (const std::size_t at : kPlaces) {
      const std::uint32_t letter = word(entry, at);
      if (letter == 0) {
        break;
      }
      part += letter < 0x80 ? static_cast<char>(letter) : '?';
    }
    return part;
  }

  static std::string short_name(std::span<const std::uint8_t> entry) {
    const auto text = [&](std::size_t at, std::size_t size) {
      std::string part;
      for (std::size_t index = at; index < at + size && entry[index] != ' '; ++index) {
        part += static_cast<char>(entry[index]);
      }
      return part;
    };
    const std::string extension = text(8, 3);
    return extension.empty() ? text(0, 8) : text(0, 8) + "." + extension;
  }

  const DiskImage& card_;
  std::uint32_t sectors_per_cluster_ = 0; // 0: not a FAT32 card
  std::uint32_t table_ = 0;
  std::uint64_t data_ = 0;
  std::uint32_t root_ = 0;
};

} // namespace

std::vector<std::uint8_t> read_fat32_file(const DiskImage& card, std::string_view path, std::size_t most) {
  const Volume volume(card);
  if (!volume.good()) {
    return {};
  }
  Entry entry = volume.root();
  while (!path.empty()) {
    const std::size_t slash = std::min(path.find('/'), path.size());
    const auto found = entry.folder ? volume.find(entry, path.substr(0, slash)) : std::nullopt;
    if (!found) {
      return {};
    }
    entry = *found;
    path.remove_prefix(std::min(slash + 1, path.size()));
  }
  if (entry.folder || entry.size > most) {
    return {};
  }
  std::vector<std::uint8_t> bytes = volume.read(entry.cluster, entry.size);
  if (bytes.size() < entry.size) {
    return {};
  }
  bytes.resize(entry.size);
  return bytes;
}

} // namespace vitrine::devices
