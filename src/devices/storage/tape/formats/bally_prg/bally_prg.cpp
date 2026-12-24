// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/bally_prg/bally_prg.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <utility>

namespace vitrine::devices {
namespace {

// The Kansas City standard: a 1 is eight cycles of 2400 Hz and a 0 four of 1200 Hz.
constexpr int kStatesPerSecond = 3'500'000; // the tape blocks' reference
constexpr int kOneCycles = 8;
constexpr int kZeroCycles = 4;
constexpr int kHalfOne = kStatesPerSecond / 2400 / 2;
constexpr int kHalfZero = kStatesPerSecond / 1200 / 2;

// The lengths of BASIC's own recordings, in bits: it takes the characters in no faster than it prints them.
constexpr int kLeaderBits = 900;
constexpr int kStopBits = 12;
constexpr int kLineBits = 164; // after a line, which it stores or runs
constexpr int kTrailerBits = 300;
constexpr std::uint8_t kLineEnd = 0x0D;

// The keywords' characters, from 68h, and before them the two signs that ASCII has not (the table at 2064h in the
// BASIC cartridge).
constexpr std::uint8_t kTimes = 0x62;
constexpr std::uint8_t kDivided = 0x63;
constexpr std::uint8_t kFirstKeyword = 0x68;
constexpr std::array<std::string_view, 16> kKeywords = {
    "LIST",   "CLEAR", "RUN", "NEXT",  "LINE",  "IF",   "GOTO", "GOSUB",
    "RETURN", "BOX",   "FOR", "INPUT", "PRINT", "STEP", "RND",  "TO"};
bool is_keyword(std::uint8_t byte) { return byte >= kFirstKeyword && byte < kFirstKeyword + kKeywords.size(); }
bool is_digit(std::uint8_t byte) { return byte >= '0' && byte <= '9'; }

constexpr std::size_t kLongest = 0x8000; // the longest known has 20,230 bytes

void add_bits(TapeBlock& block, bool one, int count) {
  const int half = one ? kHalfOne : kHalfZero;
  for (int cycle = 0; cycle < count * (one ? kOneCycles : kZeroCycles); ++cycle) {
    block.add_period(half, true);
    block.add_period(half, false);
  }
}

} // namespace

bool is_bally_prg(std::span<const std::uint8_t> image) {
  int lines = 0;
  int numbered = 0;
  bool has_keyword = false;
  const auto skip = [&](std::size_t at, auto&& matches) {
    while (at < image.size() && matches(image[at])) {
      ++at;
    }
    return at;
  };
  const auto is_space = [](std::uint8_t byte) { return byte == ' '; };
  for (std::size_t start = 0; start < image.size();) {
    const std::size_t end = skip(start, [](std::uint8_t byte) { return byte != kLineEnd; });
    const std::size_t number = skip(start, is_space);
    if (number < end) {
      ++lines;
      const std::size_t after = skip(number, is_digit);
      if (after != number) {
        ++numbered;
        const std::size_t statement = skip(after, is_space);
        has_keyword = has_keyword || (statement < end && is_keyword(image[statement]));
      }
    }
    start = end + 1;
  }
  return has_keyword && lines >= 2 && numbered * 10 >= lines * 7;
}

std::string bally_listing(std::span<const std::uint8_t> image) {
  std::string text;
  for (const std::uint8_t byte : image) {
    if (is_keyword(byte)) {
      text += kKeywords[static_cast<std::size_t>(byte - kFirstKeyword)];
      text += ' ';
    } else if (byte == kLineEnd) {
      text += '\n';
    } else if (byte == kTimes) {
      text += "\u00D7";
    } else if (byte == kDivided) {
      text += "\u00F7";
    } else {
      text += byte >= 0x20 && byte < 0x7F ? static_cast<char>(byte) : '?';
    }
  }
  return text;
}

std::vector<TapeBlock> read_bally_prg(std::span<const std::uint8_t> image, std::string_view /*name*/) {
  if (image.empty() || image.size() > kLongest || std::ranges::find(image, kLineEnd) == image.end()) {
    throw TapeFormatError("Not a Bally BASIC program: a .prg file holds its lines, as a 300 baud tape has them.");
  }
  TapeBlock block;
  block.type = TapeBlockType::PureData;
  block.data.assign(image.begin(), image.end());
  block.add_info(TapeInfo::DataBytes, std::to_string(image.size()) + " Bytes");
  add_bits(block, true, kLeaderBits);
  for (const std::uint8_t byte : image) {
    add_bits(block, false, 1);
    for (int bit = 0; bit < 8; ++bit) {
      add_bits(block, ((byte >> bit) & 1) != 0, 1);
    }
    add_bits(block, true, byte == kLineEnd ? kLineBits : kStopBits);
  }
  add_bits(block, true, kTrailerBits);
  std::vector<TapeBlock> blocks;
  blocks.push_back(std::move(block));
  return blocks;
}

} // namespace vitrine::devices
