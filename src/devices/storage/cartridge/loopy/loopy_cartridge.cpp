// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/loopy/loopy_cartridge.h"

#include <algorithm>
#include <array>
#include <bit>
#include <utility>

namespace vitrine::devices {
namespace {

std::uint32_t long_at(std::span<const std::uint8_t> rom, std::size_t place) {
  std::uint32_t value = 0;
  for (const std::uint8_t byte : rom.subspan(place, 4)) {
    value = value << 8 | byte;
  }
  return value;
}

// Where the program begins, 0E000080h, and the same with the bytes of each word changed over
constexpr std::array<std::uint8_t, 4> kBegin = {0x0E, 0x00, 0x00, 0x80};
constexpr std::array<std::uint8_t, 4> kSwapped = {0x00, 0x0E, 0x80, 0x00};

bool words_swapped(std::span<const std::uint8_t> image) {
  if (std::ranges::equal(image.first(kBegin.size()), kBegin)) {
    return false;
  }
  if (std::ranges::equal(image.first(kSwapped.size()), kSwapped)) {
    return true;
  }
  // Without a header, what its program returns with tells: 000Bh.
  constexpr std::uint8_t kReturn = 0x0B;
  int in_order = 0;
  int swapped = 0;
  for (std::size_t place = 0; place + 1 < image.size(); place += 2) {
    in_order += image[place] == 0 && image[place + 1] == kReturn ? 1 : 0;
    swapped += image[place] == kReturn && image[place + 1] == 0 ? 1 : 0;
  }
  return swapped > in_order;
}

} // namespace

bool is_loopy_cartridge(std::span<const std::uint8_t> start) {
  constexpr std::size_t kSaves = 0x10; // the battery's memory begins at 02000000h
  constexpr std::size_t kHeader = 0x20;
  constexpr std::array<std::uint8_t, 4> kSavesBegin = {0x02, 0x00, 0x00, 0x00};
  constexpr std::array<std::uint8_t, 4> kSavesSwapped = {0x00, 0x02, 0x00, 0x00};
  if (start.size() < kHeader) {
    return false;
  }
  const auto first = start.first(kBegin.size());
  const auto saves = start.subspan(kSaves, kSavesBegin.size());
  return (std::ranges::equal(first, kBegin) && std::ranges::equal(saves, kSavesBegin)) ||
         (std::ranges::equal(first, kSwapped) && std::ranges::equal(saves, kSavesSwapped));
}

std::vector<std::uint8_t> loopy_in_order(std::span<const std::uint8_t> image) {
  std::vector<std::uint8_t> rom(image.begin(), image.end());
  if (rom.size() >= kSmallestLoopyCartridge && words_swapped(rom)) {
    for (std::size_t place = 0; place + 1 < rom.size(); place += 2) {
      std::swap(rom[place], rom[place + 1]);
    }
  }
  return rom;
}

std::size_t loopy_save_size(std::span<const std::uint8_t> rom) {
  constexpr std::size_t kUsual = 0x2000, kMost = 0x100000, kFirst = 0x10, kLast = 0x14;
  if (rom.size() < kSmallestLoopyCartridge) {
    return kUsual;
  }
  const std::size_t size = std::size_t{long_at(rom, kLast)} - long_at(rom, kFirst) + 1;
  return size > 1 && size <= kMost ? std::bit_ceil(size) : kUsual;
}

} // namespace vitrine::devices
