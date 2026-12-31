// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/memory_card/vmu/vmu_flash.h"

#include <algorithm>
#include <array>
#include <format>
#include <stdexcept>
#include <utility>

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

// Saved data has its header, with a description, pictures and a sum of itself, at the start. Its size in bytes, or 0.
std::size_t data_size(std::span<const std::uint8_t> data) {
  constexpr std::size_t kHeader = 0x80, kPicture = 0x200, kSum = 0x46;
  constexpr std::array<std::size_t, 4> kEyecatches = {0, 0x1F80, 0x11C0, 0x800}; // a larger picture, in three kinds
  if (data.size() < kHeader) {
    return 0;
  }
  const unsigned pictures = word(data, 0x40);
  const unsigned eyecatch = word(data, 0x44);
  const std::size_t rest = word(data, 0x48) | std::size_t{word(data, 0x4A)} << 16;
  if (pictures < 1 || pictures > 3 || eyecatch >= kEyecatches.size() || rest > data.size()) {
    return 0;
  }
  const std::size_t size = kHeader + pictures * kPicture + kEyecatches[eyecatch] + rest;
  if (size > data.size()) {
    return 0;
  }
  unsigned sum = 0;
  for (std::size_t at = 0; at < size; ++at) {
    sum ^= at == kSum || at == kSum + 1 ? 0U : static_cast<unsigned>(data[at]) << 8;
    for (int bit = 0; bit < 8; ++bit) {
      sum = (sum & 0x8000) != 0 ? (sum << 1 ^ 0x1021) & 0xFFFF : sum << 1;
    }
  }
  return sum == word(data, kSum) ? size : 0;
}

constexpr std::size_t kLastBlock = 0xFFFA, kFreeBlock = 0xFFFC, kEntries = kDirectoryBlocks * kBlock / kEntrySize;
constexpr std::uint8_t kDataType = 0x33;

std::size_t entry_at(std::size_t index) { // the directory goes from the top block down
  return (kDirectory - index * kEntrySize / kBlock) * kBlock + index * kEntrySize % kBlock;
}
std::size_t next_of(std::span<const std::uint8_t> flash, std::size_t block) {
  return word(flash, kTable * kBlock + block * 2);
}
std::size_t user_blocks(std::span<const std::uint8_t> flash) {
  return std::min<std::size_t>(word(flash, kRoot * kBlock + 0x50), kDirectory - kDirectoryBlocks + 1);
}

void put_name(std::span<std::uint8_t> entry, std::string_view name) {
  std::ranges::fill(entry.subspan(4, kVmuNameLength), std::uint8_t{' '});
  for (std::size_t index = 0; index < std::min(name.size(), kVmuNameLength); ++index) {
    const char c = name[index];
    const bool plain = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || c == '.' || c == '_';
    const bool small = c >= 'a' && c <= 'z';
    entry[4 + index] = static_cast<std::uint8_t>(plain ? c : (small ? c - 'a' + 'A' : '_'));
  }
}

std::string text(std::span<const std::uint8_t> data) {
  std::string out;
  out.reserve(data.size());
  for (const std::uint8_t byte : data) {
    if (byte == 0) {
      break;
    }
    out.push_back(static_cast<char>(byte));
  }
  out.erase(out.find_last_not_of(' ') + 1);
  return out;
}

} // namespace

VmuVmi vmu_vmi(std::span<const std::uint8_t> data) {
  constexpr std::size_t kVmiSize = 108;
  if (data.size() != kVmiSize) {
    throw std::runtime_error("This .vmi is cut short: a Visual Memory import is 108 bytes.");
  }
  VmuVmi vmi;
  vmi.description_ = text(data.subspan(0, 32));
  vmi.copyright_ = text(data.subspan(32, 32));
  vmi.date_ = text(data.subspan(64, 16));
  vmi.resource_name_ = text(data.subspan(80, 8));
  vmi.memory_name_ = text(data.subspan(88, 12));
  vmi.mode_ = static_cast<std::uint16_t>(data[100] | static_cast<std::uint16_t>(data[101]) << 8);
  vmi.size_ = static_cast<std::uint32_t>(data[104]) | static_cast<std::uint32_t>(data[105]) << 8 |
              static_cast<std::uint32_t>(data[106]) << 16 | static_cast<std::uint32_t>(data[107]) << 24;
  return vmi;
}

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
  if (size % kBlock == kEntrySize && data.size() > kEntrySize && (data[0] == kGameType || data[0] == kDataType) &&
      word(data, 0x18) * kBlock + kEntrySize == size) {
    return VmuFile::Entry;
  }
  if (size > kUserBlocks * kBlock) {
    return VmuFile::None;
  }
  return is_game(data) ? VmuFile::Game : data.size() == size && data_size(data) != 0 ? VmuFile::Data : VmuFile::None;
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
  const auto save = vmu_loose_save(file, name);
  std::vector<std::uint8_t> flash = blank_vmu_flash();
  if (!save || !add_vmu_save(flash, *save)) {
    return {};
  }
  return flash;
}

std::vector<std::uint8_t> vmu_flash_as(VmuFile kind, std::span<const std::uint8_t> flash) {
  std::vector<std::uint8_t> out(flash.begin(), flash.end());
  if (kind == VmuFile::TurnedFlash) {
    turn(out);
  }
  return out;
}

bool VmuSave::game() const { return entry[0] == kGameType; }

std::string VmuSave::name() const {
  std::string out(entry.begin() + 4, entry.begin() + 4 + kVmuNameLength);
  out.erase(std::ranges::find(out, '\0'), out.end());
  out.erase(out.find_last_not_of(' ') + 1);
  return out;
}

std::string VmuSave::date() const {
  const auto* d = entry.data() + 0x10;
  return std::format("{:02X}{:02X}-{:02X}-{:02X} {:02X}:{:02X}:{:02X}", d[0], d[1], d[2], d[3], d[4], d[5], d[6]);
}

std::vector<VmuSave> vmu_saves(std::span<const std::uint8_t> flash) {
  std::vector<VmuSave> out;
  for (std::size_t index = 0; index < kEntries; ++index) {
    const auto entry = flash.subspan(entry_at(index), kEntrySize);
    if (entry[0] != kGameType && entry[0] != kDataType) {
      continue;
    }
    VmuSave save;
    std::ranges::copy(entry, save.entry.begin());
    save.index = index;
    const std::size_t blocks = word(entry, 0x18);
    std::size_t block = word(entry, 2);
    while (save.blocks.size() < blocks) {
      if (block >= user_blocks(flash) || std::ranges::find(save.blocks, block) != save.blocks.end()) {
        save.problem = "the chain of its blocks is broken";
        break;
      }
      save.blocks.push_back(static_cast<std::uint16_t>(block));
      const auto part = flash.subspan(block * kBlock, kBlock);
      save.data.insert(save.data.end(), part.begin(), part.end());
      block = next_of(flash, block);
    }
    if (save.problem.empty() && block != kLastBlock) {
      save.problem = "the chain of its blocks is longer than its entry says";
    }
    out.push_back(std::move(save));
  }
  return out;
}

std::size_t vmu_free_blocks(std::span<const std::uint8_t> flash) {
  std::size_t free = 0;
  for (std::size_t block = 0; block < user_blocks(flash); ++block) {
    free += next_of(flash, block) == kFreeBlock ? 1 : 0;
  }
  return free;
}

std::optional<VmuSave> vmu_loose_save(std::span<const std::uint8_t> file, std::string_view name) {
  VmuSave save;
  const VmuFile kind = vmu_file(file, file.size());
  if (kind == VmuFile::Entry) {
    std::ranges::copy(file.first(kEntrySize), save.entry.begin());
    save.data.assign(file.begin() + kEntrySize, file.end());
    turn(save.data);
    return save;
  }
  if (kind != VmuFile::Game && kind != VmuFile::Data) {
    return std::nullopt;
  }
  save.data.assign(file.begin(), file.end());
  save.data.resize((file.size() + kBlock - 1) / kBlock * kBlock);
  save.entry[0] = kind == VmuFile::Game ? kGameType : kDataType;
  put_name(save.entry, name);
  std::ranges::copy(kDate, save.entry.begin() + 0x10);
  put_word(save.entry, 0x18, save.data.size() / kBlock);
  put_word(save.entry, 0x1A, kind == VmuFile::Game ? 1 : 0); // the header's block
  return save;
}

std::vector<std::uint8_t> vmu_dci_of(const VmuSave& save) {
  std::vector<std::uint8_t> out(save.entry.begin(), save.entry.end());
  auto data = save.data;
  turn(data);
  out.insert(out.end(), data.begin(), data.end());
  return out;
}

bool add_vmu_save(std::span<std::uint8_t> flash, const VmuSave& save) {
  const std::size_t count = save.data.size() / kBlock;
  std::vector<std::size_t> blocks;
  if (save.game()) { // it runs from where it lies
    for (std::size_t block = 0; block < std::min(count, user_blocks(flash)) && next_of(flash, block) == kFreeBlock;
         ++block) {
      blocks.push_back(block);
    }
  } else {
    for (std::size_t block = user_blocks(flash); block-- > 0 && blocks.size() < count;) {
      if (next_of(flash, block) == kFreeBlock) {
        blocks.push_back(block);
      }
    }
  }
  std::size_t index = 0;
  while (index < kEntries && flash[entry_at(index)] != 0) {
    ++index;
  }
  if (count == 0 || blocks.size() != count || index == kEntries) {
    return false;
  }
  for (std::size_t i = 0; i < count; ++i) {
    std::ranges::copy(std::span(save.data).subspan(i * kBlock, kBlock), flash.subspan(blocks[i] * kBlock).begin());
    link(flash, blocks[i], i + 1 < count ? blocks[i + 1] : kLastBlock);
  }
  const auto entry = flash.subspan(entry_at(index), kEntrySize);
  std::ranges::copy(save.entry, entry.begin());
  put_word(entry, 2, blocks.front());
  put_word(entry, 0x18, count);
  return true;
}

void delete_vmu_save(std::span<std::uint8_t> flash, const VmuSave& save) {
  for (const auto block : save.blocks) {
    link(flash, block, kFreeBlock);
  }
  std::ranges::fill(flash.subspan(entry_at(save.index), kEntrySize), std::uint8_t{0});
}

void rename_vmu_save(std::span<std::uint8_t> flash, const VmuSave& save, std::string_view name) {
  put_name(flash.subspan(entry_at(save.index), kEntrySize), name);
}

std::string vmu_save_title(const VmuSave& save) {
  const std::size_t header = word(save.entry, 0x1A) * kBlock;
  std::string out;
  for (std::size_t i = 0; i < 16 && header + i < save.data.size(); ++i) {
    const char c = static_cast<char>(save.data[header + i]);
    if (c < ' ' || c > '~') {
      break;
    }
    out += c;
  }
  out.erase(out.find_last_not_of(' ') + 1);
  return out;
}

} // namespace vitrine::devices
