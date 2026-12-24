// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/sd_card/fat32_card.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <memory>
#include <string_view>
#include <utility>

namespace vitrine::devices {
namespace {

// Written from Microsoft's "FAT32 File System Specification" (2000).
constexpr std::size_t kSector = 512;
constexpr std::uint32_t kPartitionStart = 2048;
constexpr std::uint32_t kReservedSectors = 32;
constexpr std::uint32_t kEntriesPerSector = 128;
constexpr std::uint32_t kFirstCluster = 2;
// With fewer clusters than 65,525 it would be FAT16.
constexpr std::uint32_t kFewestClusters = 65'600;
constexpr std::uint32_t kSpareClusters = 8'192; // 4 MB to save in
constexpr std::uint32_t kCapacityUnit = 1'024;  // a card's size is told in units of 512K
constexpr std::uint32_t kEndOfChain = 0x0FFFFFFF;
constexpr std::size_t kEntry = 32;
constexpr std::size_t kLongNamePart = 13;
constexpr std::uint8_t kFolderAttribute = 0x10;
constexpr std::uint8_t kFileAttribute = 0x20;
constexpr std::uint8_t kLongNameAttribute = 0x0F;
constexpr std::uint16_t kDate = (2023 - 1980) << 9 | 1 << 5 | 1; // 1 January 2023, the X16's year

struct Node {
  std::string name;
  std::string short_name; // eleven characters
  bool long_name = false;
  const CardFile* file = nullptr; // null: a folder
  std::vector<std::unique_ptr<Node>> children;
};

char upper(char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c; }

bool same_name(std::string_view a, std::string_view b) {
  return std::ranges::equal(a, b, [](char x, char y) { return upper(x) == upper(y); });
}

bool allowed_in_short_name(char c) {
  constexpr std::string_view kSigns = "$%'-_@~`!(){}^#&";
  return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || kSigns.find(c) != std::string_view::npos;
}

// The name in eight and three characters, and whether that is the whole of it.
void set_short_name(Node& node, const Node& folder) {
  constexpr std::size_t kStem = 8;
  constexpr std::size_t kExtension = 3;
  const std::string_view name = node.name;
  const std::size_t dot = name.rfind('.');
  const std::string_view stem = name.substr(0, dot);
  const std::string_view extension = dot == std::string_view::npos ? std::string_view{} : name.substr(dot + 1);
  const auto pack = [&](std::string_view part, std::size_t most) {
    std::string out;
    for (const char c : part) {
      if (!allowed_in_short_name(c)) {
        node.long_name = true;
      }
      if (allowed_in_short_name(upper(c)) && out.size() < most) {
        out += upper(c);
      } else if (out.size() == most) {
        node.long_name = true;
      }
    }
    return out;
  };
  std::string packed = pack(stem, kStem);
  std::string packed_extension = pack(extension, kExtension);
  if (packed.empty()) {
    node.long_name = true;
  }
  packed_extension.resize(kExtension, ' ');
  const auto padded = [&](std::string text) {
    text.resize(kStem, ' ');
    return text + packed_extension;
  };
  node.short_name = padded(packed);
  if (!node.long_name) {
    return;
  }
  for (int number = 1;; ++number) {
    const std::string tail = "~" + std::to_string(number);
    node.short_name = padded(packed.substr(0, kStem - tail.size()) + tail);
    const bool taken = std::ranges::any_of(folder.children, [&](const std::unique_ptr<Node>& other) {
      return other.get() != &node && other->short_name == node.short_name;
    });
    if (!taken) {
      return;
    }
  }
}

Node& child_named(Node& folder, std::string_view name) {
  for (const auto& child : folder.children) {
    if (same_name(child->name, name)) {
      return *child;
    }
  }
  folder.children.push_back(std::make_unique<Node>());
  Node& child = *folder.children.back();
  child.name = name;
  set_short_name(child, folder);
  return child;
}

std::uint32_t clusters_for(std::size_t bytes) { return static_cast<std::uint32_t>((bytes + kSector - 1) / kSector); }

std::size_t entries_of(const Node& node) {
  return 1 + (node.long_name ? (node.name.size() + kLongNamePart - 1) / kLongNamePart : 0);
}

std::uint32_t folder_clusters(const Node& folder) {
  std::size_t entries = 3; // itself, its parent, and the end
  for (const auto& child : folder.children) {
    entries += entries_of(*child);
  }
  return clusters_for(entries * kEntry);
}

std::uint32_t tree_clusters(const Node& node) {
  if (node.file != nullptr) {
    return clusters_for(node.file->data.size());
  }
  std::uint32_t total = folder_clusters(node);
  for (const auto& child : node.children) {
    total += tree_clusters(*child);
  }
  return total;
}

class Card {
public:
  explicit Card(const Node& root) {
    clusters_ = std::max(kFewestClusters, tree_clusters(root) + kSpareClusters);
    fat_sectors_ = (clusters_ + kFirstCluster + kEntriesPerSector - 1) / kEntriesPerSector;
    const std::uint32_t used = kPartitionStart + kReservedSectors + 2 * fat_sectors_ + clusters_;
    const std::uint32_t sectors = (used + kCapacityUnit - 1) / kCapacityUnit * kCapacityUnit;
    partition_sectors_ = used - kPartitionStart;
    bytes_.resize(sectors * kSector);
    set_entry(0, 0x0FFFFFF8);
    set_entry(1, kEndOfChain);
    write_folder(root, 0);
    write_partition_table();
    write_boot_sector();
    // the second copy of the table
    const std::size_t fat = fat_start() * kSector;
    const std::size_t length = fat_sectors_ * kSector;
    std::copy_n(bytes_.begin() + static_cast<std::ptrdiff_t>(fat), length,
                bytes_.begin() + static_cast<std::ptrdiff_t>(fat + length));
  }
  [[nodiscard]] std::vector<std::uint8_t> take() { return std::move(bytes_); }

private:
  void put16(std::size_t at, std::uint32_t value) {
    bytes_[at] = static_cast<std::uint8_t>(value);
    bytes_[at + 1] = static_cast<std::uint8_t>(value >> 8);
  }
  void put32(std::size_t at, std::uint32_t value) {
    put16(at, value);
    put16(at + 2, value >> 16);
  }
  void put_text(std::size_t at, std::string_view text) {
    for (const char c : text) {
      bytes_[at] = static_cast<std::uint8_t>(c);
      ++at;
    }
  }
  void put_mark(std::size_t sector_start) {
    bytes_[sector_start + 510] = 0x55;
    bytes_[sector_start + 511] = 0xAA;
  }
  [[nodiscard]] static std::uint32_t fat_start() { return kPartitionStart + kReservedSectors; }
  void set_entry(std::uint32_t cluster, std::uint32_t value) { put32(fat_start() * kSector + cluster * 4, value); }
  [[nodiscard]] std::size_t cluster_at(std::uint32_t cluster) const {
    return (fat_start() + 2 * static_cast<std::size_t>(fat_sectors_) + cluster - kFirstCluster) * kSector;
  }

  std::uint32_t allocate(std::uint32_t count) {
    const std::uint32_t first = next_cluster_;
    for (std::uint32_t index = 0; index < count; ++index) {
      set_entry(first + index, index + 1 == count ? kEndOfChain : first + index + 1);
    }
    next_cluster_ += count;
    return count == 0 ? 0 : first;
  }

  std::uint32_t write_folder(const Node& folder, std::uint32_t parent) {
    const bool root = next_cluster_ == kFirstCluster;
    const std::uint32_t cluster = allocate(folder_clusters(folder));
    std::size_t at = cluster_at(cluster);
    if (!root) {
      write_entry(at, ".          ", kFolderAttribute, cluster, 0);
      write_entry(at + kEntry, "..         ", kFolderAttribute, parent, 0);
      at += 2 * kEntry;
    }
    for (const auto& child : folder.children) {
      std::uint32_t first = 0;
      std::uint32_t size = 0;
      if (child->file == nullptr) {
        first = write_folder(*child, root ? 0 : cluster); // the root is told as 0
      } else {
        const auto& data = child->file->data;
        size = static_cast<std::uint32_t>(data.size());
        first = allocate(clusters_for(data.size()));
        if (first != 0) {
          std::copy(data.begin(), data.end(), bytes_.begin() + static_cast<std::ptrdiff_t>(cluster_at(first)));
        }
      }
      if (child->long_name) {
        at = write_long_name(at, *child);
      }
      write_entry(at, child->short_name, child->file == nullptr ? kFolderAttribute : kFileAttribute, first, size);
      at += kEntry;
    }
    return cluster;
  }

  void write_entry(std::size_t at, std::string_view name, std::uint8_t attribute, std::uint32_t cluster,
                   std::uint32_t size) {
    put_text(at, name);
    bytes_[at + 11] = attribute;
    put16(at + 16, kDate);
    put16(at + 18, kDate);
    put16(at + 20, cluster >> 16);
    put16(at + 24, kDate);
    put16(at + 26, cluster);
    put32(at + 28, size);
  }

  // The parts of a long name come last first, each with a sum of the short name they belong to.
  std::size_t write_long_name(std::size_t at, const Node& node) {
    std::uint8_t sum = 0;
    for (const char c : node.short_name) {
      sum = static_cast<std::uint8_t>(((sum & 1) << 7) + (sum >> 1) + static_cast<std::uint8_t>(c));
    }
    static constexpr std::array<std::size_t, kLongNamePart> kPlaces{1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};
    const std::size_t parts = entries_of(node) - 1;
    for (std::size_t part = parts; part > 0; --part) {
      bytes_[at] = static_cast<std::uint8_t>(part | (part == parts ? 0x40u : 0u));
      bytes_[at + 11] = kLongNameAttribute;
      bytes_[at + 13] = sum;
      for (std::size_t index = 0; index < kLongNamePart; ++index) {
        const std::size_t place = (part - 1) * kLongNamePart + index;
        std::uint32_t character = 0xFFFF;
        if (place < node.name.size()) {
          const auto byte = static_cast<std::uint8_t>(node.name[place]);
          character = byte < 0x80 ? byte : static_cast<std::uint8_t>('_');
        } else if (place == node.name.size()) {
          character = 0;
        }
        put16(at + kPlaces[index], character);
      }
      at += kEntry;
    }
    return at;
  }

  void write_partition_table() {
    constexpr std::size_t kFirstPartition = 446;
    constexpr std::uint8_t kFat32ByBlocks = 0x0C;
    bytes_[kFirstPartition + 4] = kFat32ByBlocks;
    put32(kFirstPartition + 8, kPartitionStart);
    put32(kFirstPartition + 12, partition_sectors_);
    put_mark(0);
  }

  void write_boot_sector() {
    const std::size_t at = kPartitionStart * kSector;
    bytes_[at] = 0xEB;
    bytes_[at + 1] = 0x58;
    bytes_[at + 2] = 0x90;
    put_text(at + 3, "MSWIN4.1");
    put16(at + 11, static_cast<std::uint32_t>(kSector));
    bytes_[at + 13] = 1; // sectors in a cluster
    put16(at + 14, kReservedSectors);
    bytes_[at + 16] = 2; // tables
    bytes_[at + 21] = 0xF8;
    put16(at + 24, 63); // a track's sectors, and heads
    put16(at + 26, 255);
    put32(at + 28, kPartitionStart);
    put32(at + 32, partition_sectors_);
    put32(at + 36, fat_sectors_);
    put32(at + 44, kFirstCluster);
    put16(at + 48, 1); // the information sector, and the boot sector's copy
    put16(at + 50, 6);
    bytes_[at + 64] = 0x80;
    bytes_[at + 66] = 0x29;
    put32(at + 67, 0x16161616);
    put_text(at + 71, "X16        FAT32   ");
    put_mark(at);
    const std::size_t information = at + kSector;
    put32(information, 0x41615252);
    put32(information + 484, 0x61417272);
    put32(information + 488, clusters_ - (next_cluster_ - kFirstCluster));
    put32(information + 492, next_cluster_);
    put_mark(information);
    std::copy_n(bytes_.begin() + static_cast<std::ptrdiff_t>(at), 2 * kSector,
                bytes_.begin() + static_cast<std::ptrdiff_t>(at + 6 * kSector));
  }

  std::vector<std::uint8_t> bytes_;
  std::uint32_t clusters_ = 0;
  std::uint32_t fat_sectors_ = 0;
  std::uint32_t partition_sectors_ = 0;
  std::uint32_t next_cluster_ = kFirstCluster;
};

} // namespace

std::vector<std::uint8_t> make_fat32_card(std::span<const CardFile> files) {
  Node root;
  for (const CardFile& file : files) {
    Node* folder = &root;
    std::string_view name = file.name;
    for (auto slash = name.find('/'); slash != std::string_view::npos; slash = name.find('/')) {
      if (slash != 0) {
        folder = &child_named(*folder, name.substr(0, slash));
      }
      name.remove_prefix(slash + 1);
    }
    if (!name.empty() && folder->file == nullptr) {
      child_named(*folder, name).file = &file;
    }
  }
  return Card(root).take();
}

} // namespace vitrine::devices
