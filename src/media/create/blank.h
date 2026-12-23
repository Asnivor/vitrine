// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/create/hard_disk.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

// New media: disks formatted as their machine formats them, with nothing on them, and empty tapes.

namespace vitrine::media {

struct Blank {
  std::string_view id;        // "c64", as `media create` takes it
  std::string_view extension; // "d64"
  std::string_view name;      // "Commodore 1541 disk"
  std::string_view note;      // "170K"
  bool labelled = false;      // whether it can have a name
  bool sized = false;         // whether its size is the user's to choose
  std::uint32_t least = 0, most = 0; // megabytes, if it is
  int partitions = 0;                // how many it can be divided into; 0: that isn't for it
};

[[nodiscard]] std::span<const Blank> blanks();
[[nodiscard]] const Blank* find_blank(std::string_view id);

struct BlankOptions {
  std::string_view label;       // cut to what the disk's filing system takes
  std::uint32_t serial = 1;     // tells one disk from another where the format has a number for it
  std::uint32_t megabytes = 20; // of a hard disk
  std::span<const NewPartition> partitions = {}; // of one that has them; none: one that is all of it
};

// The image. Throws std::runtime_error, with a message for the user, if the options can't be met.
[[nodiscard]] std::vector<std::uint8_t> make_blank(const Blank& blank, const BlankOptions& options);
// The same, without its empty parts: for a hard disk that may be larger than memory.
[[nodiscard]] SparseImage blank_image(const Blank& blank, const BlankOptions& options);

} // namespace vitrine::media
