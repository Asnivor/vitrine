// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa mia/medium/neo-geo-pocket.cpp (the sizes of the chips)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/ngp/cartridge.h"

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <string_view>

namespace vitrine::cores::ngp {
namespace {

using devices::NgpFlash;

constexpr std::size_t kHeader = 0x40;
constexpr std::size_t kTitle = 0x24;

bool has_title(std::span<const std::uint8_t> image, std::string_view title) {
  return image.size() >= kTitle + title.size() &&
         std::equal(title.begin(), title.end(), image.begin() + kTitle,
                    [](char letter, std::uint8_t byte) { return static_cast<std::uint8_t>(letter) == byte; });
}

// Two of the dumps that are around hold only the used part of a larger chip, on which the game keeps its scores.
std::size_t whole_size(std::span<const std::uint8_t> image) {
  if (image.size() == NgpFlash::kSmallest) {
    if (has_title(image, "DELTA WARP")) {
      return NgpFlash::kMiddle;
    }
    if (has_title(image, "Prize Game")) {
      return NgpFlash::kLargest;
    }
  }
  constexpr std::size_t kTwo = NgpFlash::kLargest;
  for (const std::size_t size :
       {NgpFlash::kSmallest, NgpFlash::kMiddle, kTwo, kTwo + NgpFlash::kSmallest, kTwo + NgpFlash::kMiddle}) {
    if (image.size() <= size) {
      return size;
    }
  }
  return Cartridge::kLargest;
}

} // namespace

void Cartridge::check(std::span<const std::uint8_t> image) {
  if (image.size() < kHeader || image.size() > kLargest) {
    throw std::runtime_error("A Neo Geo Pocket cartridge has up to 4 MB.");
  }
}

void Cartridge::insert(std::span<const std::uint8_t> image) {
  check(image);
  data_.assign(whole_size(image), 0xFF);
  std::ranges::copy(image, data_.begin());
  original_ = data_;
  const std::span<std::uint8_t> all(data_);
  const std::size_t first = std::min(all.size(), NgpFlash::kLargest);
  chips_[0].set_data(all.first(first));
  chips_[1].set_data(all.subspan(first));
}

void Cartridge::remove() {
  for (NgpFlash& chip : chips_) {
    chip.set_data({});
  }
  data_.clear();
  original_.clear();
}

void Cartridge::power_on() {
  for (NgpFlash& chip : chips_) {
    chip.power_on();
  }
}

void Cartridge::sync_state(emu::StateArchive& archive) {
  for (NgpFlash& chip : chips_) {
    chip.sync_state(archive);
  }
  // Only what a game has changed: the whole would make each state 4 MB.
  constexpr std::size_t kBlock = 0x10000;
  std::uint64_t changed = 0;
  for (std::size_t at = 0; at < data_.size(); at += kBlock) {
    if (!std::equal(data_.begin() + static_cast<std::ptrdiff_t>(at),
                    data_.begin() + static_cast<std::ptrdiff_t>(at + kBlock),
                    original_.begin() + static_cast<std::ptrdiff_t>(at))) {
      changed |= std::uint64_t{1} << (at / kBlock);
    }
  }
  archive.sync("changed", changed);
  for (std::size_t at = 0; at < data_.size(); at += kBlock) {
    const auto block = std::span(data_).subspan(at, kBlock);
    if ((changed >> (at / kBlock) & 1) != 0) {
      archive.sync_array("flash", block);
    } else if (archive.is_reading()) {
      std::ranges::copy(std::span(original_).subspan(at, kBlock), block.begin());
    }
  }
}

} // namespace vitrine::cores::ngp
