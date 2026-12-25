// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/pc_tape/pc_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <cstddef>

namespace vitrine::devices {
namespace {

constexpr std::int64_t kLongerThanZero = 2625; // of 3.5 MHz: a 1 takes 3500, a 0 1750
constexpr std::size_t kLeastLeader = 512;
constexpr std::size_t kHeaderBytes = 10;
constexpr std::uint8_t kSync = 0x16;
constexpr std::uint8_t kHeaderMark = 0xA5;

std::optional<PcTapeFile> read_header(const std::vector<std::uint8_t>& bits) {
  const auto byte_at = [&](std::size_t at) {
    unsigned value = 0;
    for (std::size_t bit = 0; bit < 8; ++bit) {
      value = value << 1 | bits[at + bit];
    }
    return static_cast<std::uint8_t>(value);
  };
  std::size_t ones = 0;
  for (std::size_t at = 0; at + 1 + (1 + kHeaderBytes) * 8 <= bits.size(); ++at) {
    if (bits[at] != 0) {
      ++ones;
      continue;
    }
    const bool after_leader = ones >= kLeastLeader;
    ones = 0;
    const std::size_t sync = at + 1;
    if (!after_leader || byte_at(sync) != kSync || byte_at(sync + 8) != kHeaderMark) {
      continue;
    }
    constexpr std::size_t kNameBytes = 8;
    PcTapeFile file;
    for (std::size_t letter = 0; letter < kNameBytes; ++letter) {
      file.name += static_cast<char>(byte_at(sync + (2 + letter) * 8));
    }
    file.name.erase(file.name.find_last_not_of(' ') + 1);
    file.kind = byte_at(sync + (2 + kNameBytes) * 8);
    return file;
  }
  return std::nullopt;
}

} // namespace

bool PcTapeFile::is_basic() const { return (kind & 0xE0) != 0; }

std::optional<PcTapeFile> decode_pc_tape(const std::vector<TapeBlock>& blocks) {
  const auto signal = tape_signal(blocks);
  // Which half of a cycle comes first depends on the recording.
  for (const std::size_t first : {std::size_t{0}, std::size_t{1}}) {
    std::vector<std::uint8_t> bits;
    for (std::size_t at = first; at + 1 < signal.size(); at += 2) {
      bits.push_back(signal[at].tstates + signal[at + 1].tstates > kLongerThanZero ? 1 : 0);
    }
    if (auto file = read_header(bits)) {
      return file;
    }
  }
  return std::nullopt;
}

} // namespace vitrine::devices
