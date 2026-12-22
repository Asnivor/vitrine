// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <array>
#include <format>
#include <set>
#include <string_view>

// The FAT filing system, 12, 16 and 32 bits: MS-DOS, the MSX, the Atari ST, the PC-98 and the rest. From Microsoft's
// "FAT: General Overview of On-Disk Format" (1.03).

namespace vitrine::media {
namespace {

struct Layout {
  std::uint32_t sector = 512; // bytes
  std::uint32_t cluster = 0;  // bytes
  std::uint64_t fat = 0;      // where the first is
  std::uint64_t fat_bytes = 0;
  std::uint64_t root = 0; // FAT12/16: where the root folder is
  std::uint32_t root_entries = 0;
  std::uint32_t root_cluster = 0; // FAT32
  std::uint64_t data = 0;         // cluster 2
  std::uint32_t clusters = 0;
  int bits = 12;
};

// The layout from a boot sector's parameters, if they make sense for a disk this size.
std::optional<Layout> from_boot_sector(const Source& source) {
  const auto b = source.bytes(0, 512);
  Layout l;
  l.sector = le16(b, 11);
  const std::uint32_t per_cluster = b[13], reserved = le16(b, 14), fats = b[16];
  l.root_entries = le16(b, 17);
  std::uint64_t total = le16(b, 19), fat_sectors = le16(b, 22);
  if (total == 0) {
    total = le32(b, 32);
  }
  if (fat_sectors == 0) {
    fat_sectors = le32(b, 36);
    l.root_cluster = le32(b, 44);
  }
  const auto power = [](std::uint32_t x) { return x != 0 && (x & (x - 1)) == 0; };
  if (!power(l.sector) || l.sector < 128 || l.sector > 4096 || !power(per_cluster) || reserved == 0 || fats == 0 ||
      fats > 4 || fat_sectors == 0 || total == 0 || (l.root_entries == 0 && l.root_cluster < 2)) {
    return std::nullopt;
  }
  l.cluster = per_cluster * l.sector;
  l.fat = std::uint64_t{reserved} * l.sector;
  l.fat_bytes = fat_sectors * l.sector;
  l.root = l.fat + fats * l.fat_bytes;
  l.data = l.root + (l.root_entries * 32ull + l.sector - 1) / l.sector * l.sector;
  const std::uint64_t whole = total * l.sector;
  // an image may be cut short of its last, empty tracks, but not of its folders
  if (whole <= l.data || l.data >= source.size() || whole > source.size() * 4) {
    return std::nullopt;
  }
  const std::uint64_t clusters = (whole - l.data) / l.cluster;
  l.bits = l.root_entries == 0 ? 32 : clusters < 4085 ? 12 : 16;
  if (clusters > 0x0FFFFFF0 || (clusters + 2) * static_cast<std::uint64_t>(l.bits) / 8 > l.fat_bytes + l.sector) {
    return std::nullopt;
  }
  l.clusters = static_cast<std::uint32_t>(clusters);
  return l;
}

// Disks from before the parameters (PC-DOS 1, many MSX and some ST disks) go by the FAT's first byte.
std::optional<Layout> from_media_byte(const Source& source) {
  struct Known {
    std::uint8_t media;
    std::uint64_t size;
    std::uint32_t per_cluster, fat_sectors, root_entries;
  };
  static constexpr std::array kKnown = {Known{0xFE, 163840, 1, 1, 64},   Known{0xFF, 327680, 2, 1, 112},
                                        Known{0xFC, 184320, 1, 2, 64},   Known{0xFD, 368640, 2, 2, 112},
                                        Known{0xF8, 368640, 2, 2, 112},  Known{0xF9, 737280, 2, 3, 112},
                                        Known{0xFA, 327680, 2, 1, 112},  Known{0xFB, 655360, 2, 2, 112},
                                        Known{0xF9, 1228800, 1, 7, 224}, Known{0xF0, 1474560, 1, 9, 224}};
  const auto fat = source.bytes(512, 3);
  for (const auto& k : kKnown) {
    if (fat[0] == k.media && fat[1] == 0xFF && fat[2] == 0xFF && source.size() == k.size) {
      Layout l;
      l.cluster = k.per_cluster * 512;
      l.fat = 512;
      l.fat_bytes = k.fat_sectors * 512ull;
      l.root = 512 + 2 * l.fat_bytes;
      l.root_entries = k.root_entries;
      l.data = l.root + k.root_entries * 32ull;
      l.clusters = static_cast<std::uint32_t>((k.size - l.data) / l.cluster);
      return l;
    }
  }
  return std::nullopt;
}

std::string short_name(std::span<const std::uint8_t> e) {
  const auto part = [&](std::size_t from, std::size_t count, bool lower) {
    std::string s;
    for (std::size_t i = from; i < from + count; ++i) {
      std::uint8_t c = i == 0 && e[0] == 0x05 ? 0xE5 : e[i];
      if (lower && c >= 'A' && c <= 'Z') {
        c = static_cast<std::uint8_t>(c + 32);
      }
      if (c >= 0x20 && c < 0x7F) {
        s += static_cast<char>(c);
      } else {
        s += std::format("{{{:02X}}}", c);
      }
    }
    s.erase(s.find_last_not_of(' ') + 1);
    return s;
  };
  auto name = part(0, 8, (e[12] & 0x08) != 0);
  if (const auto extension = part(8, 3, (e[12] & 0x10) != 0); !extension.empty()) {
    name += "." + extension;
  }
  return name;
}

std::string utf8(std::u16string_view text) {
  std::string out;
  for (std::size_t i = 0; i < text.size(); ++i) {
    std::uint32_t c = text[i];
    if (c >= 0xD800 && c < 0xDC00 && i + 1 < text.size() && text[i + 1] >= 0xDC00 && text[i + 1] < 0xE000) {
      c = 0x10000 + ((c - 0xD800) << 10) + (text[++i] - 0xDC00u);
    } else if (c >= 0xD800 && c < 0xE000) {
      c = 0xFFFD;
    }
    if (c < 0x80) {
      out += static_cast<char>(c);
    } else if (c < 0x800) {
      out += static_cast<char>(0xC0 | c >> 6);
      out += static_cast<char>(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
      out += static_cast<char>(0xE0 | c >> 12);
      out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
      out += static_cast<char>(0x80 | (c & 0x3F));
    } else {
      out += static_cast<char>(0xF0 | c >> 18);
      out += static_cast<char>(0x80 | (c >> 12 & 0x3F));
      out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
      out += static_cast<char>(0x80 | (c & 0x3F));
    }
  }
  return out;
}

class Fat : public FilingSystem {
public:
  Fat(std::shared_ptr<const Source> source, const Layout& layout) : source_(std::move(source)), l_(layout) {}

  [[nodiscard]] std::string name() const override { return std::format("FAT{}", l_.bits); }

  // The FAT must begin as one and the root folder hold only entries DOS makes.
  [[nodiscard]] bool plausible() const {
    const auto fat = source_->bytes(l_.fat, 4);
    // the first byte is the media's, F0 or F8 to FF, and the rest of the two entries is ones; the ST's own formatter
    // leaves them 0, and FTL's games all but the first
    const bool begins = (fat[0] >= 0xF8 || fat[0] == 0xF0) && fat[1] == 0xFF;
    const bool zero = (fat[0] == 0 || fat[0] == 0xFF) && fat[1] == 0 && fat[2] == 0;
    if (!begins && !zero) {
      return false;
    }
    int entries = 0, wrong = 0;
    const auto root = l_.bits == 32 ? chain(l_.root_cluster, l_.cluster).bytes
                                    : source_->bytes(l_.root, std::size_t{l_.root_entries} * 32);
    for (std::size_t i = 0; i + 32 <= root.size() && root[i] != 0; i += 32) {
      const auto e = std::span(root).subspan(i, 32);
      if (e[0] == 0xE5 || (e[11] & 0x3F) == 0x0F) {
        continue;
      }
      ++entries;
      const bool letters = std::ranges::all_of(e.first(11), [](std::uint8_t c) { return c >= 0x20 || c == 0x05; });
      const auto first = first_cluster(e);
      if (!letters || (e[11] & 0xC0) != 0 || first == 1 || first >= l_.clusters + 2) {
        ++wrong;
      }
    }
    return entries == 0 ? begins : wrong * 8 <= entries;
  }

  [[nodiscard]] std::string label() const override {
    std::string found;
    walk(nullptr, [&](std::span<const std::uint8_t> e, const std::string&) {
      if ((e[11] & 0x18) == 0x08 && found.empty()) {
        found.assign(e.begin(), e.begin() + 11);
        std::ranges::replace_if(found, [](char c) { return c < 0x20 || c > 0x7E; }, '?');
        found.erase(found.find_last_not_of(' ') + 1);
      }
    });
    return found;
  }

  [[nodiscard]] std::optional<std::uint64_t> free_bytes() const override {
    std::uint64_t free = 0;
    for (std::uint32_t c = 2; c < l_.clusters + 2; ++c) {
      free += next(c) == 0 ? l_.cluster : 0;
    }
    return free;
  }

  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* folder) const override {
    std::vector<FileEntry> files;
    walk(folder, [&](std::span<const std::uint8_t> e, const std::string& long_name) {
      if ((e[11] & 0x08) != 0 || e[0] == '.') {
        return; // the disk's name; "." and ".."
      }
      FileEntry f;
      f.name = long_name.empty() ? short_name(e) : long_name;
      f.folder = (e[11] & 0x10) != 0;
      f.size = f.folder ? 0 : le32(e, 28);
      f.where = first_cluster(e);
      static constexpr std::array<std::pair<std::uint8_t, std::string_view>, 4> kBits = {
          {{0x01, "read-only"}, {0x02, "hidden"}, {0x04, "system"}, {0x20, "archive"}}};
      for (const auto& [bit, text] : kBits) {
        if ((e[11] & bit) != 0) {
          f.attributes += (f.attributes.empty() ? "" : ", ") + std::string(text);
        }
      }
      if (const auto day = le16(e, 24); day != 0) {
        const auto time = le16(e, 22);
        f.date = std::format("{:04}-{:02}-{:02} {:02}:{:02}:{:02}", 1980 + (day >> 9), day >> 5 & 15, day & 31,
                             time >> 11, time >> 5 & 63, (time & 31) * 2);
      }
      files.push_back(std::move(f));
    });
    return files;
  }

  [[nodiscard]] FileData read(const FileEntry& file) const override {
    if (file.size == 0) {
      return {};
    }
    auto data = chain(static_cast<std::uint32_t>(file.where), file.size);
    if (data.bytes.size() > file.size) {
      data.bytes.resize(static_cast<std::size_t>(file.size));
    } else if (data.bytes.size() < file.size && data.problem.empty()) {
      data.problem = std::format("only {} of its {} bytes are on the disk", data.bytes.size(), file.size);
    }
    std::erase_if(data.bad, [&](const Range& r) { return r.offset >= file.size; });
    return data;
  }

private:
  [[nodiscard]] std::uint32_t first_cluster(std::span<const std::uint8_t> e) const {
    return le16(e, 26) | (l_.bits == 32 ? le16(e, 20) << 16 : 0);
  }
  // The entry for a cluster: 0 free, 0xFFFFFFFF the end of a file.
  [[nodiscard]] std::uint32_t next(std::uint32_t cluster) const {
    std::uint32_t value = 0, last = 0;
    if (l_.bits == 12) {
      const auto b = source_->bytes(l_.fat + cluster + cluster / 2, 2);
      value = (cluster & 1) != 0 ? le16(b, 0) >> 4 : le16(b, 0) & 0xFFF;
      last = 0xFF8;
    } else if (l_.bits == 16) {
      value = le16(source_->bytes(l_.fat + cluster * 2ull, 2), 0);
      last = 0xFFF8;
    } else {
      value = le32(source_->bytes(l_.fat + cluster * 4ull, 4), 0) & 0x0FFFFFFF;
      last = 0x0FFFFFF8;
    }
    return value >= last ? 0xFFFFFFFF : value;
  }
  // The clusters from `first` on, until there are `wanted` bytes or the file ends.
  [[nodiscard]] FileData chain(std::uint32_t first, std::uint64_t wanted) const {
    FileData data;
    std::set<std::uint32_t> seen;
    for (std::uint32_t c = first; data.bytes.size() < wanted && c != 0xFFFFFFFF; c = next(c)) {
      if (c < 2 || c >= l_.clusters + 2) {
        data.problem = "its chain of clusters leads off the disk";
        break;
      }
      if (!seen.insert(c).second) {
        data.problem = "its chain of clusters loops";
        break;
      }
      const auto at = data.bytes.size();
      data.bytes.resize(at + l_.cluster);
      if (!source_->read(l_.data + (c - 2ull) * l_.cluster, std::span(data.bytes).subspan(at))) {
        data.bad.push_back({at, l_.cluster});
      }
    }
    return data;
  }
  // Each entry of a folder, with its long name (Windows 95's) if it has one.
  template <typename F>
  void walk(const FileEntry* folder, F&& each) const {
    constexpr std::uint64_t kLargest = 65536ull * 32;
    const bool top = folder == nullptr;
    const auto d = top && l_.bits != 32
                       ? source_->bytes(l_.root, std::size_t{l_.root_entries} * 32)
                       : chain(top ? l_.root_cluster : static_cast<std::uint32_t>(folder->where), kLargest).bytes;
    std::u16string long_name;
    for (std::size_t i = 0; i + 32 <= d.size() && d[i] != 0; i += 32) {
      const auto e = std::span(d).subspan(i, 32);
      if (e[0] == 0xE5) {
        long_name.clear();
        continue;
      }
      if ((e[11] & 0x3F) == 0x0F) {
        std::u16string part;
        for (const std::size_t at : {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30}) {
          part += static_cast<char16_t>(le16(e, at));
        }
        if ((e[0] & 0x40) != 0) {
          long_name.clear();
        }
        long_name.insert(0, part);
        continue;
      }
      long_name.resize(std::min(long_name.size(), long_name.find(u'\0')));
      each(e, utf8(long_name));
      long_name.clear();
    }
  }

  std::shared_ptr<const Source> source_;
  Layout l_;
};

} // namespace

std::unique_ptr<FilingSystem> open_fat(std::shared_ptr<const Source> source) {
  for (const auto& layout : {from_boot_sector(*source), from_media_byte(*source)}) {
    if (layout) {
      if (auto fat = std::make_unique<Fat>(source, *layout); fat->plausible()) {
        return fat;
      }
    }
  }
  return nullptr;
}

} // namespace vitrine::media
