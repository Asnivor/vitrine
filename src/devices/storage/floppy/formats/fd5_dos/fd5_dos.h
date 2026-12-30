// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// The disks of Sord's FD-5, the M5's floppy unit: 40 tracks of 16 sectors of 256 bytes, the blocks 0 to 639. Its ROM
// makes them for one side; Sord's own disk has a volume for two, of which the unit's drive reads the first.
//
// Block 0 says where the rest is, in a table at 1C: the map of the blocks and the directory. The map has a word for each
// block: the next one of the file, FFFD for its last, FFFE for the system's and FFFF for a free one. A directory entry is
// 64 bytes, and holds the header that the M5's tapes have too.
struct Fd5File {
  std::string name;
  std::uint8_t type = 0;     // the tape header's: 80 a program in BASIC-F, 00 to 03 machine code
  std::uint16_t loads_at = 0, length = 0, starts_at = 0;
  std::size_t first_block = 0, blocks = 0;
  std::size_t size = 0;      // in bytes, as far as its last block is filled
  [[nodiscard]] bool basic() const { return (type & 0x80) != 0; }
};

struct Fd5Volume {
  static constexpr std::size_t kBlock = 256, kBlocksOnSide = 640, kSide = kBlocksOnSide * kBlock;
  static constexpr std::uint16_t kEnd = 0xFFFD, kSystem = 0xFFFE, kFree = 0xFFFF;
  std::string label;
  std::vector<Fd5File> files;
  std::vector<std::uint16_t> map; // of the blocks on the side that is read; empty when it can't be read
  // A file's blocks, in order. They stop at damage, short of what the file says it has.
  [[nodiscard]] std::vector<std::size_t> chain(const Fd5File& file) const;
  [[nodiscard]] std::size_t free_blocks() const;
};

// `block`: reads one of the 640, or gives nothing. None when it isn't such a disk, or its directory can't be read.
using Fd5BlockReader = std::function<std::vector<std::uint8_t>(std::size_t)>;
[[nodiscard]] std::optional<Fd5Volume> read_fd5_volume(const Fd5BlockReader& block);
// Whether an image that begins with `start` has the table that describes one.
[[nodiscard]] bool is_fd5_disk(std::span<const std::uint8_t> start);

} // namespace vitrine::devices
