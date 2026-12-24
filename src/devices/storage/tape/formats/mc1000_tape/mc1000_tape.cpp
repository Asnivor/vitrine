// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/mc1000_tape/mc1000_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <bit>
#include <cstddef>

namespace vitrine::devices {
namespace {

constexpr std::size_t kNameSize = 14;
constexpr std::uint8_t kReturn = 0x0D;

// Half cycles, in the deck's periods of 1/3.5 MHz.
constexpr int kOneHalf = 1270;
constexpr int kZeroHalf = 2540;
constexpr int kLongerThanOne = (kOneHalf + kZeroHalf) / 2;
constexpr int kLeaderOnes = 4096;
constexpr int kLeaderZeros = 256;
constexpr int kLeastLeader = 64; // of each, for the ROM

std::optional<Mc1000TapeFile> split(std::span<const std::uint8_t> bytes) {
  Mc1000TapeFile file;
  std::size_t at = 0;
  while (at < bytes.size() && at < kNameSize) {
    const std::uint8_t character = bytes[at];
    ++at;
    if (character == kReturn) {
      break;
    }
    file.raw_name.push_back(character);
  }
  if (at + 4 > bytes.size()) {
    return std::nullopt;
  }
  const auto word = [&](std::size_t offset) {
    return static_cast<std::uint16_t>(bytes[at + offset] | (bytes[at + offset + 1] << 8));
  };
  file.start = word(0);
  file.end = word(2);
  const auto rest = bytes.subspan(at + 4);
  file.data.assign(rest.begin(), rest.end());
  return file;
}

void add_cycle(TapeBlock& block, bool one) {
  const int half = one ? kOneHalf : kZeroHalf;
  block.add_period(half, false);
  block.add_period(half, true);
}

void add_byte(TapeBlock& block, std::uint8_t value) {
  add_cycle(block, true);
  for (int bit = 0; bit < 8; ++bit) {
    add_cycle(block, ((value >> bit) & 1) != 0);
  }
  add_cycle(block, std::popcount(value) % 2 == 0);
}

} // namespace

bool Mc1000TapeFile::is_basic() const {
  return std::all_of(raw_name.begin(), raw_name.end(),
                     [](std::uint8_t character) { return character >= ' ' && character < 0x7F; });
}

std::string Mc1000TapeFile::name() const {
  std::string text = is_basic() ? std::string(raw_name.begin(), raw_name.end()) : std::string{};
  while (!text.empty() && text.back() == ' ') {
    text.pop_back();
  }
  return text;
}

bool is_mc1000_cas(std::span<const std::uint8_t> image) {
  const auto file = split(image);
  return file && !file->data.empty() && file->end > file->start &&
         static_cast<std::size_t>(file->end - file->start) == file->data.size();
}

Mc1000TapeFile read_mc1000_cas(std::span<const std::uint8_t> image) {
  if (!is_mc1000_cas(image)) {
    throw TapeFormatError("Not an MC-1000 .cas file: its addresses don't add up to its length");
  }
  return *split(image);
}

std::vector<TapeBlock> mc1000_tape_blocks(std::span<const std::uint8_t> image) {
  const Mc1000TapeFile file = read_mc1000_cas(image);
  TapeBlock block;
  block.type = TapeBlockType::StandardSpeedData;
  block.add_info(TapeInfo::Title, file.is_basic() ? "BASIC: " + file.name() : "Program (TLOAD)");
  for (int count = 0; count < kLeaderOnes; ++count) {
    add_cycle(block, true);
  }
  for (int count = 0; count < kLeaderZeros; ++count) {
    add_cycle(block, false);
  }
  for (const std::uint8_t value : image) {
    add_byte(block, value);
  }
  add_cycle(block, true); // the last bit needs the edge after it
  return {std::move(block)};
}

std::optional<Mc1000TapeFile> decode_mc1000_tape(const std::vector<TapeBlock>& blocks) {
  std::vector<std::uint8_t> bits;
  for (const auto& run : tape_signal(blocks)) {
    if (!run.level) {
      bits.push_back(run.tstates < kLongerThanOne ? 1 : 0);
    }
  }
  std::size_t at = 0;
  const auto run_of = [&](std::uint8_t value) {
    const std::size_t from = at;
    while (at < bits.size() && bits[at] == value) {
      ++at;
    }
    return at - from;
  };
  while (at < bits.size()) {
    if (run_of(1) < kLeastLeader || run_of(0) < kLeastLeader) {
      if (at < bits.size() && bits[at] == 0) {
        run_of(0);
      }
      continue;
    }
    std::vector<std::uint8_t> bytes;
    while (true) {
      run_of(0);
      if (at + 10 > bits.size()) {
        break;
      }
      unsigned value = 0;
      unsigned ones = bits[at + 9];
      for (std::size_t bit = 0; bit < 8; ++bit) {
        value |= static_cast<unsigned>(bits[at + 1 + bit]) << bit;
        ones += bits[at + 1 + bit];
      }
      if (ones % 2 == 0) {
        break;
      }
      bytes.push_back(static_cast<std::uint8_t>(value));
      at += 10;
    }
    auto file = split(bytes);
    if (file && file->end > file->start) {
      file->data.resize(std::min<std::size_t>(file->data.size(), static_cast<std::size_t>(file->end - file->start)));
      return file;
    }
  }
  return std::nullopt;
}

} // namespace vitrine::devices
