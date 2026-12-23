// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Hard disks partitioned and formatted, and volumes formatted anew. A hard disk is mostly nothing, so only what isn't
// is given.

namespace vitrine::media {

struct SparseImage {
  std::uint64_t size = 0;
  std::vector<std::pair<std::uint64_t, std::vector<std::uint8_t>>> pieces; // by place; all else is zeros

  [[nodiscard]] std::vector<std::uint8_t> whole() const;
};

enum class DiskSystem : std::uint8_t { Fat, Fat12, Fat16, Fat32, AmigaOfs, AmigaFfs }; // Fat: whichever suits the size

struct NewPartition {
  std::uint32_t megabytes = 0; // 0: an equal part of what the others leave
  std::string name;            // the volume's; cut to what its filing system takes
  DiskSystem system = DiskSystem::Fat;
};

struct NewHardDisk {
  std::uint32_t megabytes = 0;
  std::vector<NewPartition> partitions;
  std::uint32_t serial = 1; // tells one disk from another
};

// Partitions as the user writes them, apart by spaces or commas: a size in MB or "rest", then a name and a filing
// system if wanted, as "200:GAMES:fat32". Throws std::invalid_argument.
[[nodiscard]] std::vector<NewPartition> parse_partitions(std::string_view text);

// With a PC's table of up to four partitions, all FAT, the first of which the computer starts from once it has a
// system. Each throws std::runtime_error, with a reason for the user, for sizes that don't go.
[[nodiscard]] SparseImage pc_hard_disk(const NewHardDisk& disk);
// With an Amiga's Rigid Disk Block, up to ten partitions called DH0 on, each AmigaDOS.
[[nodiscard]] SparseImage amiga_hard_disk(const NewHardDisk& disk);

struct FormatOptions {
  std::string name;
  std::uint32_t serial = 1;
  // where a FAT partition starts and the shape its disk has, both in sectors, which its boot sector says
  std::uint32_t hidden = 0, sectors = 63, heads = 16;
};
// A volume with nothing on it. The pieces are all that its filing system reads; what was elsewhere can stay.
[[nodiscard]] SparseImage format_volume(DiskSystem system, std::uint64_t size, const FormatOptions& options);

// Prints a message, waits for a key and starts again: for the boot sector `at` in `sector`, with the message after it.
void put_boot_message(std::span<std::uint8_t> sector, std::size_t code_at, std::size_t message_at);

} // namespace vitrine::media
