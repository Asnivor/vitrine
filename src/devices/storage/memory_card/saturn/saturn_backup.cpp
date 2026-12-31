// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/memory_card/saturn/saturn_backup.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <stdexcept>

namespace vitrine::devices {
namespace {

using Bytes = std::vector<std::uint8_t>;
using View = std::span<const std::uint8_t>;

constexpr std::string_view kMark = "BackUpRam Format";
constexpr std::size_t kTag = 4;           // at the start of each block: 80000000h in a save's first
constexpr std::size_t kHeader = 30;       // name, language, comment, date and size
constexpr std::size_t kFirstBlock = 2;    // the mark fills the first, and the second stays empty
constexpr std::size_t kLeastBlock = 0x40; // the console's own memory's
constexpr std::string_view kBupMark = "Vmem";

std::uint32_t be32(View d, std::size_t at) {
  return static_cast<std::uint32_t>(d[at]) << 24 | static_cast<std::uint32_t>(d[at + 1]) << 16 |
         static_cast<std::uint32_t>(d[at + 2]) << 8 | d[at + 3];
}
void put32(std::uint8_t* to, std::uint32_t value) {
  for (int i = 0; i < 4; ++i) {
    to[i] = static_cast<std::uint8_t>(value >> (24 - 8 * i));
  }
}

bool mark_at(View file, std::size_t at, std::size_t step) {
  if (at + (kMark.size() - 1) * step >= file.size()) {
    return false;
  }
  for (std::size_t i = 0; i < kMark.size(); ++i) {
    if (file[at + i * step] != static_cast<std::uint8_t>(kMark[i])) {
      return false;
    }
  }
  return true;
}

// The memory that begins at `at`, up to the end of the file.
std::optional<SaturnBackup> backup_at(View file, std::size_t at) {
  for (const std::size_t step : {std::size_t{1}, std::size_t{2}}) {
    const std::size_t first = at + step - 1;
    std::size_t block = 0;
    while (mark_at(file, first + block * step, step)) {
      block += kMark.size();
    }
    if (block >= kLeastBlock && (block & (block - 1)) == 0) {
      return SaturnBackup{at, (file.size() - at) / step, block, step == 2};
    }
  }
  return std::nullopt;
}

std::size_t block_size(View memory) {
  const auto found = backup_at(memory, 0);
  return found && !found->spaced ? found->block : 0;
}

std::string text(View bytes) {
  std::string out(bytes.begin(), bytes.end());
  out.erase(std::find(out.begin(), out.end(), '\0'), out.end());
  return out;
}
void put_text(std::uint8_t* to, std::string_view from, std::size_t length) {
  std::fill_n(to, length, std::uint8_t{0});
  std::ranges::copy(from.substr(0, length), to);
}

// Everything of a save but the blocks' tags follows on from block to block: the header, the numbers of the blocks after
// the first, a zero, and the data.
class Chain {
public:
  Chain(View memory, std::size_t block, std::size_t first) : memory_(memory), block_(block) {
    blocks.push_back(static_cast<std::uint16_t>(first));
  }
  // The next byte, or nullopt if the save has no further block.
  std::optional<std::uint8_t> next() {
    if (at_ == block_) {
      if (++index_ >= blocks.size()) {
        --index_;
        return std::nullopt;
      }
      at_ = kTag;
    }
    return memory_[blocks[index_] * block_ + at_++];
  }

  std::vector<std::uint16_t> blocks;

private:
  View memory_;
  std::size_t block_, index_ = 0, at_ = kTag;
};

SaturnSave read_save(View memory, std::size_t block, std::size_t first) {
  SaturnSave save;
  const auto header = memory.subspan(first * block + kTag, kHeader);
  save.name = text(header.first(kSaturnNameLength));
  save.language = header[kSaturnNameLength];
  save.comment = text(header.subspan(kSaturnNameLength + 1, kSaturnCommentLength));
  save.date = be32(header, 22);
  const std::uint32_t size = be32(header, 26);
  const std::size_t count = memory.size() / block;

  Chain chain(memory, block, first);
  for (std::size_t i = 0; i < kHeader; ++i) {
    (void)chain.next();
  }
  for (;;) {
    const auto high = chain.next(), low = chain.next();
    if (!high || !low) {
      save.problem = "the list of its blocks breaks off";
      break;
    }
    const std::size_t number = static_cast<std::size_t>(*high) << 8 | *low;
    if (number == 0) {
      break;
    }
    if (number < kFirstBlock || number >= count || std::ranges::find(chain.blocks, number) != chain.blocks.end()) {
      save.problem = "the list of its blocks is damaged";
      break;
    }
    chain.blocks.push_back(static_cast<std::uint16_t>(number));
  }
  if (save.problem.empty()) {
    save.data.reserve(std::min<std::size_t>(size, memory.size()));
    while (save.data.size() < size) {
      const auto byte = chain.next();
      if (!byte) {
        save.problem = "it has fewer blocks than its length needs";
        break;
      }
      save.data.push_back(*byte);
    }
  }
  save.blocks = std::move(chain.blocks);
  return save;
}

std::vector<std::uint16_t> free_blocks(View memory, std::size_t block) {
  std::vector<bool> used(memory.size() / block);
  for (const auto& save : saturn_saves(memory)) {
    for (const auto number : save.blocks) {
      used[number] = true;
    }
  }
  std::vector<std::uint16_t> out;
  for (std::size_t i = kFirstBlock; i < used.size(); ++i) {
    if (!used[i]) {
      out.push_back(static_cast<std::uint16_t>(i));
    }
  }
  return out;
}

} // namespace

bool is_saturn_backup(View start) { return backup_at(start, 0).has_value(); }

std::vector<SaturnBackup> saturn_backups(View file) {
  std::vector<SaturnBackup> out;
  auto first = backup_at(file, 0);
  if (!first) {
    return out;
  }
  const std::size_t own = kSaturnMemory * (first->spaced ? 2 : 1);
  if (first->block == kLeastBlock && file.size() > own) {
    if (const auto second = backup_at(file, own)) {
      first->size = kSaturnMemory;
      return {*first, *second};
    }
  }
  if (first->size < kSaturnMemory || first->size % first->block != 0) {
    return out;
  }
  out.push_back(*first);
  return out;
}

Bytes saturn_backup_in(View file, const SaturnBackup& part) {
  Bytes out(part.size);
  for (std::size_t i = 0; i < part.size; ++i) {
    out[i] = file[part.offset + (part.spaced ? 2 * i + 1 : i)];
  }
  return out;
}

void put_saturn_backup(std::span<std::uint8_t> file, const SaturnBackup& part, View memory) {
  for (std::size_t i = 0; i < std::min(part.size, memory.size()); ++i) {
    file[part.offset + (part.spaced ? 2 * i + 1 : i)] = memory[i];
  }
}

Bytes spaced_saturn_backup(View memory) {
  Bytes out(memory.size() * 2, 0xFF);
  put_saturn_backup(out, {0, memory.size(), 0, true}, memory);
  return out;
}

Bytes blank_saturn_backup(std::size_t size) {
  Bytes memory(size);
  const std::size_t block = size <= kSaturnMemory ? kLeastBlock : size <= 0x100000 ? 0x200 : 0x400;
  for (std::size_t at = 0; at < block; at += kMark.size()) {
    std::ranges::copy(kMark, memory.begin() + static_cast<std::ptrdiff_t>(at));
  }
  return memory;
}

std::vector<SaturnSave> saturn_saves(View memory) {
  std::vector<SaturnSave> out;
  const std::size_t block = block_size(memory);
  if (block == 0) {
    return out;
  }
  for (std::size_t i = kFirstBlock; i < memory.size() / block; ++i) {
    if (be32(memory, i * block) == 0x80000000) {
      out.push_back(read_save(memory, block, i));
    }
  }
  return out;
}

std::size_t saturn_free_bytes(View memory) {
  const std::size_t block = block_size(memory);
  if (block == 0) {
    return 0;
  }
  const std::size_t blocks = free_blocks(memory, block).size();
  const std::size_t room = blocks * (block - kTag), taken = kHeader + 2 * blocks;
  return room > taken ? room - taken : 0;
}

bool add_saturn_save(std::span<std::uint8_t> memory, const SaturnSave& save) {
  const std::size_t block = block_size(memory);
  if (block == 0) {
    return false;
  }
  auto blocks = free_blocks(memory, block);
  std::size_t count = 1;
  while (count * (block - kTag) < kHeader + 2 * count + save.data.size()) {
    ++count;
  }
  if (count > blocks.size()) {
    return false;
  }
  blocks.resize(count);

  Bytes chain(kHeader);
  put_text(chain.data(), save.name, kSaturnNameLength);
  chain[kSaturnNameLength] = save.language;
  put_text(chain.data() + kSaturnNameLength + 1, save.comment, kSaturnCommentLength);
  put32(chain.data() + 22, save.date);
  put32(chain.data() + 26, static_cast<std::uint32_t>(save.data.size()));
  for (std::size_t i = 1; i < count; ++i) {
    chain.push_back(static_cast<std::uint8_t>(blocks[i] >> 8));
    chain.push_back(static_cast<std::uint8_t>(blocks[i]));
  }
  chain.insert(chain.end(), 2, std::uint8_t{0});
  chain.insert(chain.end(), save.data.begin(), save.data.end());
  chain.resize(count * (block - kTag));
  for (std::size_t i = 0; i < count; ++i) {
    std::uint8_t* const to = memory.data() + blocks[i] * block;
    put32(to, i == 0 ? 0x80000000 : 0);
    std::ranges::copy(View(chain).subspan(i * (block - kTag), block - kTag), to + kTag);
  }
  return true;
}

void delete_saturn_save(std::span<std::uint8_t> memory, const SaturnSave& save) {
  put32(memory.data() + save.blocks.front() * block_size(memory), 0);
}

void rename_saturn_save(std::span<std::uint8_t> memory, const SaturnSave& save, std::string_view name) {
  put_text(memory.data() + save.blocks.front() * block_size(memory) + kTag, name, kSaturnNameLength);
}

std::optional<SaturnSave> saturn_bup(View file) {
  if (file.size() <= kSaturnBupHeader || !std::ranges::equal(file.first(kBupMark.size()), kBupMark)) {
    return std::nullopt;
  }
  SaturnSave save;
  save.name = text(file.subspan(0x10, kSaturnNameLength));
  save.comment = text(file.subspan(0x1C, kSaturnCommentLength));
  save.language = file[0x27];
  save.date = be32(file, 0x28);
  const std::size_t size = be32(file, 0x2C);
  if (save.name.empty() || size == 0 || size > file.size() - kSaturnBupHeader) {
    return std::nullopt;
  }
  const auto data = file.subspan(kSaturnBupHeader, size);
  save.data.assign(data.begin(), data.end());
  return save;
}

Bytes saturn_bup_of(const SaturnSave& save) {
  Bytes out(kSaturnBupHeader);
  std::ranges::copy(kBupMark, out.begin());
  put_text(out.data() + 0x10, save.name, kSaturnNameLength);
  put_text(out.data() + 0x1C, save.comment, kSaturnCommentLength);
  out[0x27] = save.language;
  put32(out.data() + 0x28, save.date);
  put32(out.data() + 0x2C, static_cast<std::uint32_t>(save.data.size()));
  // the console's own blocks that it takes, as the BIOS's directory gives them
  std::size_t blocks = 1;
  while (blocks * (kLeastBlock - kTag) < kHeader + 2 * blocks + save.data.size()) {
    ++blocks;
  }
  out[0x30] = static_cast<std::uint8_t>(blocks >> 8);
  out[0x31] = static_cast<std::uint8_t>(blocks);
  put32(out.data() + 0x34, save.date);
  out.insert(out.end(), save.data.begin(), save.data.end());
  return out;
}

std::string saturn_date(std::uint32_t minutes) {
  using namespace std::chrono;
  constexpr sys_days kStart = year{1980} / January / 1;
  return std::format("{:%Y-%m-%d %H:%M:%S}", sys_seconds(kStart) + std::chrono::minutes(minutes));
}

Bytes saturn_backup_with(View file, std::size_t size) {
  std::vector<SaturnSave> saves;
  if (auto save = saturn_bup(file)) {
    saves.push_back(std::move(*save));
  } else {
    const auto parts = saturn_backups(file);
    if (parts.empty()) {
      throw std::runtime_error("This is neither a Saturn's backup memory nor a save from one.");
    }
    const auto same = std::ranges::find(parts, size, &SaturnBackup::size);
    if (same != parts.end()) {
      return saturn_backup_in(file, *same);
    }
    saves = saturn_saves(saturn_backup_in(file, parts.front()));
  }
  Bytes memory = blank_saturn_backup(size);
  for (const auto& save : saves) {
    if (save.problem.empty() && !add_saturn_save(memory, save)) {
      throw std::runtime_error(
          std::format("The saves in it don't all fit into {}K: \"{}\" is one too many.", size / 1024, save.name));
    }
  }
  return memory;
}

} // namespace vitrine::devices
