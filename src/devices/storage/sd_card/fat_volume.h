// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/hard_disk/disk_image.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices {

enum class FatResult : std::uint8_t { kDone, kNotFound, kExists, kBadName, kDenied, kNotEmpty, kFull, kNoCard };

// Which entry of which folder: a file's place on the card, which stays while its name does.
struct FatPlace {
  std::uint32_t folder = 0; // the folder's first cluster
  std::uint32_t entry = 0;
};

struct FatFile {
  std::string name;       // the long one, if it has one
  std::string short_name; // "NAME.EXT"
  std::uint8_t attributes = 0;
  std::uint16_t date = 0;
  std::uint16_t time = 0;
  std::uint32_t size = 0;
  std::uint32_t cluster = 0; // its first
  FatPlace place;
  std::uint32_t entries = 1; // with those of its long name, which come before it
  [[nodiscard]] bool folder() const { return (attributes & 0x10) != 0; }
};

// A date and time as FAT has them.
struct FatTime {
  std::uint16_t date = 0;
  std::uint16_t time = 0;
};

// The files on a card's first FAT16 or FAT32 partition, or on a card that is one. It keeps nothing of the card but its
// layout, so it can be made anew for each thing to do. Paths have "/" between their names, long or short, in capitals
// or not; an empty one is the root.
class FatVolume {
public:
  explicit FatVolume(const DiskImage& card);
  explicit FatVolume(DiskImage& card);

  [[nodiscard]] bool good() const { return sectors_per_cluster_ != 0; }

  [[nodiscard]] std::optional<FatFile> find(std::string_view path) const;
  [[nodiscard]] std::optional<std::vector<FatFile>> list(std::string_view path) const;
  [[nodiscard]] std::optional<FatFile> at(FatPlace place) const;

  // How many bytes were read or written, which is fewer than asked for at the file's end or when the card is full.
  std::size_t read(const FatFile& file, std::uint32_t offset, std::span<std::uint8_t> bytes) const;
  std::size_t write(FatFile& file, std::uint32_t offset, std::span<const std::uint8_t> bytes, FatTime now);

  // Where a file lies: sectors of the card that follow one another.
  struct Stretch {
    std::uint32_t first = 0;
    std::uint32_t sectors = 0;
  };
  [[nodiscard]] std::vector<Stretch> stretches(const FatFile& file) const;

  // An empty file, or one emptied if there is one of that name.
  FatResult create(std::string_view path, FatTime now, FatFile& made);
  FatResult make_folder(std::string_view path, FatTime now);
  FatResult remove(std::string_view path);
  FatResult rename(std::string_view path, std::string_view new_path);

private:
  using Entry = std::span<const std::uint8_t>;

  bool describe(std::span<const std::uint8_t> boot, std::uint32_t start);
  [[nodiscard]] FatFile root() const;
  [[nodiscard]] std::vector<FatFile> files_in(std::uint32_t folder) const;
  // The folder that a path's last name is in, with that name left in `path`.
  [[nodiscard]] std::optional<FatFile> parent(std::string_view& path) const;

  [[nodiscard]] bool fixed_root(std::uint32_t folder) const { return !fat32_ && folder == 0; }
  [[nodiscard]] std::uint64_t sector_of(std::uint32_t cluster) const;
  // The sector that holds a folder's entry, or none past its end.
  [[nodiscard]] std::optional<std::uint64_t> entry_sector(std::uint32_t folder, std::uint32_t entry) const;
  [[nodiscard]] std::uint32_t next(std::uint32_t cluster) const;
  [[nodiscard]] bool in_chain(std::uint32_t cluster) const { return cluster >= 2 && cluster < clusters_ + 2; }
  void link(std::uint32_t cluster, std::uint32_t value);
  std::uint32_t allocate(std::uint32_t after); // 0 if the card is full
  void free_chain(std::uint32_t cluster);
  void count_free(int change, std::uint32_t last);
  bool clear_cluster(std::uint32_t cluster);

  bool write_entry(FatPlace place, std::span<const std::uint8_t> entry);
  bool update(const FatFile& file);
  // Finds or makes room for `count` entries one after another.
  std::optional<std::uint32_t> room_for(std::uint32_t folder, std::uint32_t count);
  FatResult add(const FatFile& folder, std::string_view name, FatFile& file);
  void erase_entries(const FatFile& file);

  const DiskImage& card_;
  DiskImage* writable_ = nullptr;
  bool fat32_ = true;
  std::uint32_t sectors_per_cluster_ = 0; // 0: no FAT
  std::uint32_t clusters_ = 0;
  std::uint64_t table_ = 0;
  std::uint32_t tables_ = 0;
  std::uint32_t table_sectors_ = 0;
  std::uint64_t root_sector_ = 0; // of FAT16's root, which has a place of its own
  std::uint32_t root_entries_ = 0;
  std::uint64_t data_ = 0;
  std::uint32_t root_ = 0;
  std::uint64_t information_ = 0; // FAT32's count of what is free, or 0
};

} // namespace vitrine::devices
