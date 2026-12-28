// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

namespace vitrine::cores::arcadia {

// A cartridge: 2K to 16K, of which each 4K is at the start of an 8K page of the processor's. What a file has beyond its
// first 4K follows there in order. 6K are of two kinds, with the last 2K in the second page or, Golf's, in the third:
// they are in every page after the first here.
class Cartridge {
public:
  static constexpr std::size_t kLargest = 0x4000;

  static void check(std::span<const std::uint8_t> image) {
    if (image.empty() || image.size() > kLargest) {
      throw std::runtime_error("This isn't a cartridge for the Arcadia 2001 and its relatives: they hold 16K at most.");
    }
  }

  void insert(std::span<const std::uint8_t> image) { image_.assign(image.begin(), image.end()); }

  [[nodiscard]] std::uint8_t read(std::uint16_t address) const {
    if (image_.empty()) {
      return 0xFF;
    }
    const std::size_t blocks = (image_.size() + kBlock - 1) / kBlock;
    const std::size_t page = (address >> 13) & 3u;
    const std::size_t block = blocks > 2 ? page : std::min(page, blocks - 1);
    if (block >= blocks) {
      return 0xFF;
    }
    // A chip of 2K is there twice
    const std::size_t first = block * kBlock;
    const std::size_t size = std::min(kBlock, image_.size() - first);
    return image_[first + (address % kBlock) % size];
  }

  [[nodiscard]] std::vector<std::uint8_t>& image() { return image_; }

private:
  static constexpr std::size_t kBlock = 0x1000;
  std::vector<std::uint8_t> image_;
};

} // namespace vitrine::cores::arcadia
