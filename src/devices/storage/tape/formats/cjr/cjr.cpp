// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The blocks are those the JR-200's ROM writes and reads: see the README.

#include "devices/storage/tape/formats/cjr/cjr.h"

#include "devices/storage/tape/formats/fsk_writer.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <cstddef>
#include <optional>
#include <utility>

namespace vitrine::devices {
namespace {

using Image = std::span<const std::uint8_t>;

// A block: two marks, its number, its size (0 is 256), its address, its data, and the sum of all these. The last block
// of a file has FFh for its number and its size, and neither data nor sum.
constexpr std::uint8_t kFirstMark = 0x02;
constexpr std::uint8_t kSecondMark = 0x2A;
constexpr std::size_t kHeadSize = 6;
constexpr std::uint8_t kEnd = 0xFF;

// A file's first block, if it has a header.
constexpr std::size_t kHeaderSize = 26;
constexpr std::size_t kNameSize = 16;
constexpr std::size_t kTypeAt = 16; // 0 BASIC, 1 machine code
constexpr std::size_t kSpeedAt = 17; // 0 for 2400 baud

constexpr std::uint16_t kHooksEnd = 0x0200;

constexpr int kTicksPerSecond = 3'500'000;
constexpr int kShort = kTicksPerSecond / 4800; // half a wave of 2400 Hz
constexpr int kLong = kTicksPerSecond / 2400;
struct Speed {
  FskWriter::Tone zero;
  FskWriter::Tone one;
};
constexpr Speed kSlow{{kLong, 4}, {kShort, 8}}; // 600 baud
constexpr Speed kFast{{kLong, 1}, {kShort, 2}}; // 2400 baud
constexpr int kStopBits = 3;

// Leaders of long half waves. The ROM looks for a file's header from 1.8 seconds after it started the tape, and a
// program that loads its next part may leave the tape running for a while first.
constexpr int kFirstLeader = 5200;
constexpr int kNextLeader = 9600;
constexpr int kBeforeBlock = 128;
constexpr int kAfterBlock = 64;

struct Block {
  Image all; // from its marks to its sum
  Image data;
  std::uint16_t address = 0;
  bool end = false;
  bool sum_right = true;

  [[nodiscard]] bool header() const { return !end && all[2] == 0 && data.size() == kHeaderSize; }
};

std::optional<Block> block_at(Image image, std::size_t at) {
  if (image.size() - at < kHeadSize || image[at] != kFirstMark || image[at + 1] != kSecondMark) {
    return std::nullopt;
  }
  Block block;
  block.address = static_cast<std::uint16_t>((image[at + 4] << 8) | image[at + 5]);
  if (image[at + 2] == kEnd && image[at + 3] == kEnd) {
    block.all = image.subspan(at, kHeadSize);
    block.end = true;
    return block;
  }
  const std::size_t size = image[at + 3] == 0 ? 256 : image[at + 3];
  if (image.size() - at < kHeadSize + size + 1) {
    return std::nullopt;
  }
  block.all = image.subspan(at, kHeadSize + size + 1);
  block.data = block.all.subspan(kHeadSize, size);
  int sum = 0;
  for (const std::uint8_t value : block.all.first(kHeadSize + size)) {
    sum += value;
  }
  block.sum_right = block.all.back() == (sum & 0xFF);
  return block;
}

std::string name_of(const Block& header) {
  std::string name;
  for (const std::uint8_t character : header.data.first(kNameSize)) {
    if (character == 0) {
      break;
    }
    name += character >= 0x20 && character < 0x7F ? static_cast<char>(character) : ' ';
  }
  name.erase(name.find_last_not_of(' ') + 1);
  return name;
}

// A one, the inverted bits from the lowest, three zeros.
void write_byte(FskWriter& signal, std::uint8_t value) {
  signal.bit(true);
  for (int number = 0; number < 8; ++number) {
    signal.bit(((value >> number) & 1) == 0);
  }
  for (int number = 0; number < kStopBits; ++number) {
    signal.bit(false);
  }
}

void write_leader(FskWriter& signal, const Speed& speed, int half_waves) {
  for (int number = 0; number < half_waves; number += speed.zero.count) {
    signal.bit(false);
  }
}

void write_block(FskWriter& signal, const Speed& speed, Image bytes) {
  write_leader(signal, speed, kBeforeBlock);
  for (const std::uint8_t value : bytes) {
    write_byte(signal, value);
  }
  write_leader(signal, speed, kAfterBlock);
}

} // namespace

bool is_cjr(Image image) {
  const auto first = block_at(image, 0);
  return first && !first->end && first->sum_right;
}

std::vector<TapeBlock> read_cjr(Image image) {
  if (!is_cjr(image)) {
    throw TapeFormatError("Not a JR-200 tape: it doesn't begin with 02h, 2Ah and a block whose sum is right");
  }
  std::vector<TapeBlock> tape;
  Speed speed = kFast; // a file without a header is at the last one's
  std::size_t at = 0;
  auto block = block_at(image, 0);
  while (block) {
    TapeBlock file;
    file.type = TapeBlockType::PureData;
    const int leader = tape.empty() ? kFirstLeader : kNextLeader;
    if (block->header()) {
      file.add_info(TapeInfo::Title, name_of(*block));
      FskWriter header(file, kSlow.zero, kSlow.one, kStopBits); // always
      write_leader(header, kSlow, leader);
      write_block(header, kSlow, block->all);
      speed = block->data[kSpeedAt] != 0 ? kSlow : kFast;
      at += block->all.size();
      block = block_at(image, at);
    } else {
      FskWriter only_leader(file, kSlow.zero, kSlow.one, kStopBits);
      write_leader(only_leader, kSlow, leader);
    }
    FskWriter signal(file, speed.zero, speed.one, kStopBits); // the header's half waves are even in number
    bool ended = false;
    while (block && !ended) {
      ended = block->end;
      write_block(signal, speed, block->all);
      at += block->all.size();
      block = block_at(image, at);
    }
    tape.push_back(std::move(file));
  }
  return tape;
}

std::vector<CjrFile> cjr_files(Image image) {
  std::vector<CjrFile> files;
  std::size_t at = 0;
  auto block = block_at(image, 0);
  while (block) {
    CjrFile file;
    if (block->header()) {
      file.name = name_of(*block);
      file.machine_code = block->data[kTypeAt] != 0;
      file.slow = block->data[kSpeedAt] != 0;
      file.problem = block->sum_right ? "" : "a block's sum is wrong";
      at += block->all.size();
      block = block_at(image, at);
    } else {
      file.machine_code = true;
    }
    file.address = block ? block->address : std::uint16_t{0};
    bool ended = false;
    while (block && !ended) {
      ended = block->end;
      if (!ended) {
        file.data.insert(file.data.end(), block->data.begin(), block->data.end());
        file.patches_system = file.patches_system || block->address < kHooksEnd;
        if (!block->sum_right) {
          file.problem = "a block's sum is wrong";
        }
      }
      at += block->all.size();
      block = block_at(image, at);
    }
    if (!ended && file.problem.empty()) {
      file.problem = "its last block is missing";
    }
    files.push_back(std::move(file));
  }
  return files;
}

} // namespace vitrine::devices
