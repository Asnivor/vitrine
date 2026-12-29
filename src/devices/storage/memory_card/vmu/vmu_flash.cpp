// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/memory_card/vmu/vmu_flash.h"

#include <algorithm>
#include <array>

namespace vitrine::devices {
namespace {

constexpr std::size_t kBlock = 512, kUserBlocks = 200, kEntrySize = 32;
constexpr std::size_t kRoot = 255, kTable = 254, kDirectory = 253, kDirectoryBlocks = 13, kBlocks = 256;
constexpr std::uint8_t kFormatted = 0x55, kGameType = 0xCC;
constexpr std::array<std::uint8_t, 8> kDate = {0x19, 0x99, 0x01, 0x01, 0, 0, 0, 4}; // decimal; Monday is day 0

unsigned word(std::span<const std::uint8_t> data, std::size_t at) {
  return data[at] | static_cast<unsigned>(data[at + 1]) << 8;
}
void put_word(std::span<std::uint8_t> data, std::size_t at, std::size_t value) {
  data[at] = static_cast<std::uint8_t>(value & 0xFF);
  data[at + 1] = static_cast<std::uint8_t>(value >> 8 & 0xFF);
}
void link(std::span<std::uint8_t> flash, std::size_t block, std::size_t next) {
  put_word(flash, kTable * kBlock + block * 2, next);
}

void turn(std::span<std::uint8_t> data) {
  constexpr std::size_t kGroup = 4;
  for (; data.size() >= kGroup; data = data.subspan(kGroup)) {
    std::ranges::reverse(data.first(kGroup));
  }
}

// A game begins with a jump, and has its header, with a name and one to three pictures, in its second block.
bool is_game(std::span<const std::uint8_t> data) {
  constexpr std::size_t kPictures = kBlock + 0x40;
  constexpr std::uint8_t kFarJump = 0x21, kJump = 0x28, kJumpMask = 0xE8;
  if (data.size() < kPictures + 2) {
    return false;
  }
  const unsigned pictures = word(data, kPictures);
  const bool named = std::ranges::any_of(data.subspan(kBlock, 16), [](std::uint8_t c) { return c > ' ' && c != 0xFF; });
  return (data[0] == kFarJump || (data[0] & kJumpMask) == kJump) && named && pictures >= 1 && pictures <= 3;
}

void add_game(std::span<std::uint8_t> flash, std::span<const std::uint8_t> game, std::string_view name) {
  constexpr std::size_t kNameSize = 12, kLast = 0xFFFA;
  const std::size_t blocks = (game.size() + kBlock - 1) / kBlock;
  std::ranges::copy(game, flash.begin());
  for (std::size_t block = 0; block < blocks; ++block) {
    link(flash, block, block + 1 < blocks ? block + 1 : kLast);
  }
  const auto entry = flash.subspan(kDirectory * kBlock, kEntrySize);
  entry[0] = kGameType;
  std::ranges::fill(entry.subspan(4, kNameSize), std::uint8_t{' '});
  for (std::size_t index = 0; index < std::min(name.size(), kNameSize); ++index) {
    const char c = name[index];
    const bool plain = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || c == '.';
    const bool small = c >= 'a' && c <= 'z';
    entry[4 + index] = static_cast<std::uint8_t>(plain ? c : (small ? c - 'a' + 'A' : '_'));
  }
  std::ranges::copy(kDate, entry.begin() + 0x10);
  put_word(entry, 0x18, blocks);
  put_word(entry, 0x1A, 1); // the header's block
}

} // namespace

VmuFile vmu_file(std::span<const std::uint8_t> data, std::uint64_t size) {
  if (size == kVmuFlashSize) {
    const std::size_t root = kRoot * kBlock;
    if (data.size() < size ||
        !std::ranges::all_of(data.subspan(root, 16), [](std::uint8_t byte) { return byte == kFormatted; })) {
      return VmuFile::None;
    }
    // Where the table is.
    return word(data, root + 0x46) == kTable ? VmuFile::Flash
                                             : (data[root + 0x45] == kTable ? VmuFile::TurnedFlash : VmuFile::None);
  }
  if (size % kBlock == kEntrySize && data.size() > kEntrySize && data[0] == kGameType &&
      word(data, 0x18) * kBlock + kEntrySize == size) {
    return VmuFile::Entry;
  }
  return size <= kUserBlocks * kBlock && is_game(data) ? VmuFile::Game : VmuFile::None;
}

std::vector<std::uint8_t> blank_vmu_flash() {
  constexpr std::size_t kFree = 0xFFFC, kLast = 0xFFFA;
  std::vector<std::uint8_t> flash(kVmuFlashSize);
  const std::span<std::uint8_t> all(flash);
  const auto root = all.subspan(kRoot * kBlock, kBlock);
  std::ranges::fill(root.first(16), kFormatted);
  std::ranges::copy(kDate, root.begin() + 0x30);
  put_word(root, 0x40, kRoot);
  put_word(root, 0x44, kRoot);
  put_word(root, 0x46, kTable);
  put_word(root, 0x48, 1);
  put_word(root, 0x4A, kDirectory);
  put_word(root, 0x4C, kDirectoryBlocks);
  put_word(root, 0x50, kUserBlocks);
  for (std::size_t block = 0; block < kBlocks; ++block) {
    link(all, block, kFree);
  }
  link(all, kRoot, kLast);
  link(all, kTable, kLast);
  for (std::size_t index = 0; index < kDirectoryBlocks; ++index) { // from the top down
    link(all, kDirectory - index, index + 1 < kDirectoryBlocks ? kDirectory - index - 1 : kLast);
  }
  return flash;
}

std::vector<std::uint8_t> vmu_flash_with(std::span<const std::uint8_t> file, std::string_view name) {
  const VmuFile kind = vmu_file(file, file.size());
  if (kind == VmuFile::None) {
    return {};
  }
  if (kind == VmuFile::Flash || kind == VmuFile::TurnedFlash) {
    std::vector<std::uint8_t> flash(file.begin(), file.end());
    if (kind == VmuFile::TurnedFlash) {
      turn(flash);
    }
    return flash;
  }
  std::vector<std::uint8_t> flash = blank_vmu_flash();
  if (kind == VmuFile::Game) {
    add_game(flash, file, name);
    return flash;
  }
  std::vector<std::uint8_t> game(file.begin() + kEntrySize, file.end());
  turn(game);
  add_game(flash, game, name);
  std::ranges::copy(file.first(kEntrySize), flash.begin() + kDirectory * kBlock);
  put_word(std::span(flash), kDirectory * kBlock + 2, 0); // it is in the first block now
  return flash;
}

} // namespace vitrine::devices
