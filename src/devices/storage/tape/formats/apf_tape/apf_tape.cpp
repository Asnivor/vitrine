// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Robbbert
// Derived from: MAME @ db241df3f0 src/lib/formats/apf_apt.cpp (the files' layout and the signal's timing)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.
// Read as pulse periods; a file of a 16K machine is taken too; the leader of an .apt is made anew.

#include "devices/storage/tape/formats/apf_tape/apf_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <iterator>
#include <numeric>
#include <string>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr int kStatesPerMillisecond = 3500; // the tape blocks' reference
constexpr int kHalfOne = kStatesPerMillisecond / 2;
constexpr int kHalfZero = kStatesPerMillisecond / 4;
constexpr int kLeaderBits = 10000;
constexpr int kSilenceMilliseconds = 1500;

constexpr std::size_t kScreen = 0x200;
constexpr std::size_t kBlock8K = 0x1E00;
constexpr std::size_t kBlock16K = 0x3E00;
constexpr std::size_t kLongest = 0x4000;
constexpr std::uint8_t kLeaderByte = 0xFF;
constexpr std::uint8_t kLeaderEnd = 0xFE; // its last bit is the 0 that ends the leader

bool is_apt(std::string_view name) {
  constexpr std::string_view kExtension = ".apt";
  return name.size() >= kExtension.size() &&
         std::ranges::equal(name.substr(name.size() - kExtension.size()), kExtension,
                            [](unsigned char left, unsigned char right) { return std::tolower(left) == right; });
}

std::span<const std::uint8_t> without_leader(std::span<const std::uint8_t> image) {
  const auto end = std::ranges::find_if(image, [](std::uint8_t byte) { return byte != kLeaderByte; });
  if (end == image.begin() || end == image.end() || *end != kLeaderEnd) {
    throw TapeFormatError("Not an APF .apt tape: it has no leader.");
  }
  const auto block = image.subspan(static_cast<std::size_t>(std::distance(image.begin(), end)) + 1);
  // what follows the block is of no use
  return block.first(std::min(block.size(), block.size() >= kBlock16K ? kBlock16K : kBlock8K));
}

void add_bit(TapeBlock& block, bool one) {
  const int half = one ? kHalfOne : kHalfZero;
  block.add_period(half, true);
  block.add_period(half, false);
}

void add_byte(TapeBlock& block, std::uint8_t byte) {
  for (int bit = 7; bit >= 0; --bit) {
    add_bit(block, ((byte >> bit) & 1) != 0);
  }
}

} // namespace

std::vector<TapeBlock> read_apf_tape(std::span<const std::uint8_t> image, std::string_view name) {
  const auto bytes = is_apt(name) ? without_leader(image) : image;
  if (bytes.size() <= kScreen || bytes.size() > kLongest) {
    throw TapeFormatError("Not an APF tape: a .cas or .cpf file holds 7680 bytes, or 15872 of a 16K machine.");
  }
  TapeBlock block;
  block.type = TapeBlockType::PureData;
  block.data.assign(bytes.begin(), bytes.end());
  block.add_info(TapeInfo::DataBytes, std::to_string(bytes.size()) + " Bytes");
  block.add_period(kSilenceMilliseconds * kStatesPerMillisecond, false);
  for (int bit = 0; bit < kLeaderBits; ++bit) {
    add_bit(block, true);
  }
  add_bit(block, false);
  for (const std::uint8_t byte : bytes) {
    add_byte(block, byte);
  }
  // The last byte of a whole block is the sum of the others. A file without it gets one.
  const auto sum = std::accumulate(
      bytes.begin(), std::prev(bytes.end()), std::uint8_t{0},
      [](std::uint8_t total, std::uint8_t byte) { return static_cast<std::uint8_t>(total + byte); });
  if (sum != bytes.back()) {
    add_byte(block, static_cast<std::uint8_t>(sum + bytes.back()));
  }
  add_bit(block, true); // so that the last bit has an end
  std::vector<TapeBlock> blocks;
  blocks.push_back(std::move(block));
  return blocks;
}

} // namespace vitrine::devices
