// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The signal is what the COP420's ROM records, measured by running it: see the README.

#include "devices/storage/tape/formats/newbrain_tape/newbrain_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <utility>

namespace vitrine::devices {

namespace {

// A block: a zero, the length, the data, the type and the sum of all but the zero. Nine zeros follow it on the tape.
constexpr std::size_t kLengthAt = 1;
constexpr std::size_t kDataAt = 3;
constexpr std::size_t kAroundData = 6;
constexpr std::size_t kZerosAfter = 9;
constexpr int kSumStart = 0x3B;
constexpr std::uint8_t kNameBlock = 0x80;
constexpr std::uint8_t kLastBlock = 0x40;
constexpr std::uint8_t kNumberMask = 0x3F;

// A program's text: a new line and a number before every line, and an end mark in place of the last number.
constexpr std::uint8_t kNewLine = 0x0D;
constexpr std::uint8_t kTextEnd = 0x04;
constexpr std::size_t kDiskRecord = 128;
constexpr std::size_t kDataBlock = 1024; // as the machine writes them
constexpr std::size_t kLongestName = 32;

// Half waves in the tape formats' clock of 3.5 MHz, of which one of the COP420's cycles has 14.
constexpr int cycles(int count) { return count * 14; }
constexpr int kPilotShort = cycles(70);
constexpr int kPilotLong = cycles(138);
constexpr int kPilotEdges = 8191;
constexpr int kOne = cycles(52); // four of them
constexpr int kZeroFirst = cycles(104);
constexpr int kZeroSecond = cycles(108);
constexpr int kPause = 140'000;

struct Block {
  std::span<const std::uint8_t> bytes; // from its first zero to its sum
  std::span<const std::uint8_t> data;
  std::uint8_t type = 0;
};

// The block that begins at `at`, if one does.
std::optional<Block> block_at(std::span<const std::uint8_t> image, std::size_t at) {
  if (image.size() - at < kAroundData || image[at] != 0) {
    return std::nullopt;
  }
  const std::size_t length = tape_detail::word(image, at + kLengthAt);
  if (image.size() - at - kAroundData < length) {
    return std::nullopt;
  }
  const auto bytes = image.subspan(at, length + kAroundData);
  int sum = kSumStart;
  for (const std::uint8_t value : bytes.subspan(kLengthAt, length + 3)) {
    sum += value;
  }
  if ((sum & 0xFFFF) != tape_detail::word(bytes, length + 4)) {
    return std::nullopt;
  }
  return Block{bytes, bytes.subspan(kDataAt, length), bytes[length + kDataAt]};
}

class SignalWriter {
public:
  explicit SignalWriter(TapeBlock& block) : block_(block) {}

  void pause() { block_.add_period(kPause, true); }
  void half_wave(int length) {
    block_.add_period(length, high_);
    high_ = !high_;
  }
  void bit(bool one) {
    if (one) {
      for (int count = 0; count < 4; ++count) {
        half_wave(kOne);
      }
    } else {
      half_wave(kZeroFirst);
      half_wave(kZeroSecond);
    }
  }
  // The highest bit first, and between two bytes a 0 and a 1.
  void byte(std::uint8_t value) {
    for (int number = 7; number >= 0; --number) {
      bit(((value >> number) & 1) != 0);
    }
    bit(false);
    bit(true);
  }

private:
  TapeBlock& block_;
  bool high_ = false;
};

std::string name_of(const Block& block) {
  std::string name;
  for (const std::uint8_t character : block.data) {
    if (character >= 0x20 && character < 0x7F) {
      name += static_cast<char>(character);
    }
  }
  return name;
}

std::string title_of(const Block& block) {
  if ((block.type & kNameBlock) != 0) {
    return "File: " + name_of(block);
  }
  return "Block " + std::to_string(block.type & kNumberMask) + ", " + std::to_string(block.data.size()) + " bytes" +
         ((block.type & kLastBlock) != 0 ? ", the last" : "");
}

TapeBlock signal_of(const Block& block) {
  TapeBlock out;
  out.type = TapeBlockType::PureData;
  out.add_info(TapeInfo::Title, title_of(block));
  SignalWriter signal(out);
  signal.pause();
  for (int edge = 0; edge < kPilotEdges; ++edge) {
    signal.half_wave((edge & 2) == 0 ? kPilotShort : kPilotLong);
  }
  signal.bit(true);
  for (const std::uint8_t value : block.bytes) {
    signal.byte(value);
  }
  for (std::size_t count = 0; count < kZerosAfter; ++count) {
    signal.byte(0);
  }
  signal.pause();
  out.data.assign(block.data.begin(), block.data.end());
  return out;
}

// The length of a program's text up to its end mark, or 0 if this isn't one.
std::size_t program_length(std::span<const std::uint8_t> image) {
  if (image.size() < kDiskRecord || image.size() % kDiskRecord != 0 || image[0] != kNewLine || image[1] < '0' ||
      image[1] > '9') {
    return 0;
  }
  std::size_t end = image.size();
  while (end > 2 && image[end - 1] == 0) {
    --end;
  }
  return image[end - 1] == kNewLine && image[end - 2] == kTextEnd ? end : 0;
}

void append_block(std::vector<std::uint8_t>& tape, std::span<const std::uint8_t> data, int type) {
  std::vector<std::uint8_t> block = {0, static_cast<std::uint8_t>(data.size() & 0xFF),
                                     static_cast<std::uint8_t>(data.size() >> 8)};
  block.insert(block.end(), data.begin(), data.end());
  block.push_back(static_cast<std::uint8_t>(type));
  int sum = kSumStart;
  for (const std::uint8_t value : block) {
    sum += value;
  }
  block.push_back(static_cast<std::uint8_t>(sum & 0xFF));
  block.push_back(static_cast<std::uint8_t>((sum >> 8) & 0xFF));
  block.insert(block.end(), kZerosAfter, std::uint8_t{0});
  tape.insert(tape.end(), block.begin(), block.end());
}

} // namespace

bool is_newbrain_tape(std::span<const std::uint8_t> image) { return block_at(image, 0).has_value(); }

std::vector<TapeBlock> read_newbrain_tape(std::span<const std::uint8_t> image) {
  if (!is_newbrain_tape(image)) {
    throw TapeFormatError("Not a NewBrain tape file: it doesn't begin with a block and its sum");
  }
  std::vector<TapeBlock> blocks;
  std::size_t at = 0;
  while (at < image.size()) {
    const auto block = block_at(image, at);
    if (!block) {
      if (image[at] == 0) {
        ++at; // the zeros after a block
        continue;
      }
      throw TapeFormatError("NewBrain tape file: the block at " + std::to_string(at) + " is damaged");
    }
    blocks.push_back(signal_of(*block));
    at += block->bytes.size();
    for (std::size_t count = 0; count < kZerosAfter && at < image.size() && image[at] == 0 && !block_at(image, at);
         ++count) {
      ++at;
    }
  }
  return blocks;
}

bool is_newbrain_program(std::span<const std::uint8_t> image) { return program_length(image) != 0; }

std::vector<TapeBlock> read_newbrain_program(std::span<const std::uint8_t> image, std::string_view name) {
  const std::size_t length = program_length(image);
  if (length == 0) {
    throw TapeFormatError("Not a NewBrain program: its lines or its end mark are missing");
  }
  const std::string title(name.substr(0, std::min(name.rfind('.'), kLongestName)));
  std::vector<std::uint8_t> tape;
  append_block(tape, std::vector<std::uint8_t>(title.begin(), title.end()), kNameBlock | 1);
  int number = 1;
  for (std::size_t at = 0; at < length; at += kDataBlock) {
    const auto part = image.subspan(at, std::min(kDataBlock, length - at));
    // a tape has every block from its last byte to its first
    const std::vector<std::uint8_t> data(part.rbegin(), part.rend());
    const bool last = at + part.size() == length;
    append_block(tape, data, (number & kNumberMask) | (last ? kLastBlock : 0));
    ++number;
  }
  return read_newbrain_tape(tape);
}

} // namespace vitrine::devices
