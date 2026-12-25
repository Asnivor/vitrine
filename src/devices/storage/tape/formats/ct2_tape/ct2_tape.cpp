// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The container was made out from the files, and the signal is the one that the TK2000's ROM writes. See the README.

#include "devices/storage/tape/formats/ct2_tape/ct2_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <string_view>

namespace vitrine::devices {
namespace {

constexpr std::array<std::uint8_t, 4> kMagic = {'C', 'T', 'K', '2'};
constexpr std::size_t kHeadSize = 4; // two letters and a length
constexpr std::string_view kLeader = "CA";
constexpr std::string_view kSync = "CB";
constexpr std::string_view kBytes = "DA";

// A piece's bytes: the name, the last piece's number, its own, what is in it, and a sum: the exclusive OR of all of
// them is FF.
constexpr std::size_t kNameSize = 6;
constexpr std::size_t kLastPieceAt = 6;
constexpr std::size_t kNumberAt = 7;
constexpr std::size_t kHeadingSize = 13;
constexpr std::size_t kStartAt = 8;
constexpr std::size_t kEndAt = 10;
constexpr std::size_t kPieceData = 8;

// Half waves, in the tape formats' 3.5 MHz, as measured on a tape that the ROM wrote.
constexpr int kZero = 861;       // 246 us
constexpr int kOne = 1722;       // 492 us; the leader's too
constexpr int kSlow = 2334;      // 667 us, before every piece
constexpr int kFirstShort = 700; // 200 us, and then a zero's: the piece's start
constexpr int kLeaderHalves = 9472;
constexpr int kSlowHalves = 64;
constexpr int kEnd = 1'750'000; // half a second

struct Chunk {
  std::string_view kind;
  std::span<const std::uint8_t> bytes;
};

// The chunks, or none if the file isn't made of them.
std::vector<Chunk> chunks_of(std::span<const std::uint8_t> image) {
  if (image.size() <= kMagic.size() || !std::equal(kMagic.begin(), kMagic.end(), image.begin())) {
    return {};
  }
  std::vector<Chunk> chunks;
  std::size_t at = kMagic.size();
  while (at + kHeadSize <= image.size()) {
    const std::string_view kind(reinterpret_cast<const char*>(image.data() + at), 2);
    const std::size_t size = image[at + 2] | (image[at + 3] << 8);
    at += kHeadSize;
    if ((kind != kLeader && kind != kSync && kind != kBytes) || at + size > image.size()) {
      return {};
    }
    chunks.push_back({kind, image.subspan(at, size)});
    at += size;
  }
  return chunks;
}

int word_at(std::span<const std::uint8_t> bytes, std::size_t at) { return bytes[at] | (bytes[at + 1] << 8); }

std::string name_of(std::span<const std::uint8_t> bytes) {
  constexpr std::uint8_t kSevenBits = 0x7F;
  std::string name;
  for (const std::uint8_t character : bytes.first(kNameSize)) {
    name += static_cast<char>(character & kSevenBits);
  }
  name.erase(name.find_last_not_of(' ') + 1);
  return name;
}

bool is_heading(const Chunk& chunk) {
  return chunk.kind == kBytes && chunk.bytes.size() == kHeadingSize && chunk.bytes[kNumberAt] == 0;
}

// Half waves that turn the level over each time, across blocks.
class Signal {
public:
  void add(TapeBlock& block, int length) {
    level_ = !level_;
    block.add_period(length, level_);
  }
  void tone(TapeBlock& block, int halves, int length) {
    for (int half = 0; half < halves; ++half) {
      add(block, length);
    }
  }
  void bytes(TapeBlock& block, std::span<const std::uint8_t> values) {
    for (const std::uint8_t value : values) {
      for (int bit = 7; bit >= 0; --bit) {
        const int half = ((value >> bit) & 1) != 0 ? kOne : kZero;
        add(block, half);
        add(block, half);
      }
    }
  }

private:
  bool level_ = false;
};

} // namespace

bool is_ct2(std::span<const std::uint8_t> image) { return !chunks_of(image).empty(); }

std::vector<Ct2File> ct2_files(std::span<const std::uint8_t> image) {
  std::vector<Ct2File> files;
  for (const Chunk& chunk : chunks_of(image)) {
    if (is_heading(chunk)) {
      Ct2File file;
      file.name = name_of(chunk.bytes);
      file.pieces = chunk.bytes[kLastPieceAt];
      file.start = static_cast<std::uint16_t>(word_at(chunk.bytes, kStartAt));
      file.end = static_cast<std::uint16_t>(word_at(chunk.bytes, kEndAt));
      files.push_back(std::move(file));
    } else if (chunk.kind == kBytes && !files.empty() && chunk.bytes.size() > kPieceData) {
      const auto data = chunk.bytes.subspan(kPieceData, chunk.bytes.size() - kPieceData - 1);
      files.back().data.insert(files.back().data.end(), data.begin(), data.end());
    }
  }
  return files;
}

std::vector<TapeBlock> ct2_tape_blocks(std::span<const std::uint8_t> image) {
  const auto chunks = chunks_of(image);
  if (chunks.empty()) {
    throw TapeFormatError("This isn't a TK2000's .ct2 tape.");
  }
  std::vector<TapeBlock> blocks;
  Signal signal;
  for (const Chunk& chunk : chunks) {
    if (blocks.empty() || chunk.kind == kLeader) {
      TapeBlock block;
      block.type = TapeBlockType::DirectRecording;
      blocks.push_back(std::move(block));
    }
    TapeBlock& block = blocks.back();
    if (chunk.kind == kLeader) {
      signal.tone(block, kLeaderHalves, kOne);
    } else if (chunk.kind == kSync) {
      signal.tone(block, kSlowHalves, kSlow);
      signal.add(block, kFirstShort);
      signal.add(block, kZero);
    } else {
      signal.bytes(block, chunk.bytes);
      if (is_heading(chunk)) {
        block.add_info(TapeInfo::Title, name_of(chunk.bytes));
      }
    }
  }
  signal.add(blocks.back(), kEnd); // whose first edge ends the last bit
  return blocks;
}

} // namespace vitrine::devices
