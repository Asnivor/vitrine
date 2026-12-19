// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/pc6001_tape/pc6001_tape.h"

#include "devices/storage/tape/formats/pc88_tape/pc88_tape.h"

#include <stdexcept>

namespace vitrine::devices {

std::vector<TapeBlock> read_pc6001_tape(std::span<const std::uint8_t> image, std::string_view name, bool short_leader) {
  if (name.ends_with(".p6t") || name.ends_with(".P6T")) {
    // P6T appends a P6 directory and a little-endian pointer to it.
    constexpr int kPointer = 4;
    if (image.size() < kPointer + 2) {
      throw std::runtime_error("Incomplete P6T tape.");
    }
    std::size_t offset = 0;
    for (int i = 0; i < kPointer; ++i) {
      offset = (offset << 8) | image[image.size() - 1 - i];
    }
    if (offset == 0 || offset > image.size() - kPointer - 2 || image[offset] != 'P' || image[offset + 1] != '6') {
      throw std::runtime_error("Invalid P6T tape directory.");
    }
    image = image.first(offset);
  } else if (!name.ends_with(".p6") && !name.ends_with(".P6") && !name.ends_with(".cas") && !name.ends_with(".CAS")) {
    return read_tape(image);
  }
  if (image.empty()) {
    throw std::runtime_error("Empty PC-6001 tape.");
  }
  // MAME pc6001.cpp snapshot_cb and TOSEC Astero: raw serial bytes.
  // N60 uses the same ten D3 bytes and six-character name as N-BASIC.
  auto blocks = read_pc88_tape(image, "data.cas", true);
  if (short_leader) {
    // Skip the initial second of space and most of the two seconds of mark.
    constexpr int kSkip = 2400 + 4800 + 3600;
    auto& block = blocks.front();
    if (block.periods.size() > kSkip && block.levels.size() > kSkip) {
      block.levels.erase(block.levels.begin(), block.levels.begin() + kSkip);
      block.periods.erase(block.periods.begin(), block.periods.begin() + kSkip);
    }
  }
  return blocks;
}
} // namespace vitrine::devices
