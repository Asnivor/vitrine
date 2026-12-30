// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Antoine Mine
// Derived from: MAME @ db241df3f0 src/lib/formats/thom_cas.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/thomson/cassette.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::cores::thomson {
namespace {
constexpr int kToBit = 3899;     // 1114 us (thom_cas.cpp TO7_BIT_LENGTH)
constexpr int kToCrossings = 13; // MAME to7_get_cassette: 6300 Hz gives 15 crossings in 15/14 of a bit, 4500 Hz 10
constexpr int kMoHalf = 1458;    // half of 833 us
constexpr int kDirectory = 0, kData = 1, kEnd = 255;

// WAV/CSW: MAME to7_get_cassette distinguishes 4500 from 6300 Hz by counting
// thirteen crossings in 15/14 of a bit. Slide the window once at each edge.
void demodulate(devices::TapeBlock& block) {
  std::size_t end = 0;
  std::int64_t window = 0;
  block.levels.resize(block.periods.size());
  for (std::size_t i = 0; i < block.periods.size(); ++i) {
    while (window < kToBit * 15 / 14 && end < block.periods.size()) {
      window += block.periods[end++];
    }
    // The window spans periods i to end-1, whose crossings are the edges after the one starting period i.
    const int crossings = static_cast<int>(end - i) - 1;
    block.levels[i] = crossings >= kToCrossings ? 1 : 0;
    window -= block.periods[i];
  }
}
} // namespace

std::vector<devices::TapeBlock> cassette(std::span<const std::uint8_t> bytes, bool mo, bool waveform) {
  if (waveform) {
    auto blocks = devices::read_tape(bytes);
    if (!mo) {
      for (auto& block : blocks) {
        demodulate(block);
      }
    }
    return blocks;
  }
  if (bytes.empty() || bytes.size() > 1024 * 1024) {
    throw std::runtime_error("Expected a Thomson K7 cassette image up to 1 MiB.");
  }
  std::vector<devices::TapeBlock> blocks;
  bool level = false;
  const auto bit = [&](bool one) {
    if (mo) {
      // A one has a mid-cell transition. Every cell ends with a transition.
      if (one) {
        blocks.back().add_period(kMoHalf, level);
        level = !level;
      }
      blocks.back().add_period(one ? kMoHalf : 2 * kMoHalf, level);
      level = !level;
    } else {
      blocks.back().add_period(kToBit, one);
    }
  };
  const auto byte = [&](int value) {
    if (!mo) {
      bit(false); // TO asynchronous start, least significant bit first, two stops
    }
    for (int i = 0; i < 8; ++i) {
      bit((value & (mo ? 0x80 >> i : 1 << i)) != 0);
    }
    if (!mo) {
      bit(true);
      bit(true);
    }
  };
  const auto leader = [&](int count) {
    for (int i = 0; i < count; ++i) {
      bit(!mo);
    }
  };
  const int fill = mo ? 1 : 255;
  std::size_t position = 0;
  while (position < bytes.size()) {
    // MAME mo5_k5_load skips DCMO6 and DCMOTO emulator signatures before
    // each leader. Bomber (MO6) has one before every 254-byte record.
    if (mo && bytes.size() - position >= 6 && bytes[position] == 'D' && bytes[position + 1] == 'C' &&
        bytes[position + 2] == 'M' && bytes[position + 3] == 'O') {
      position += bytes[position + 4] == 'T' && bytes[position + 5] == 'O' ? 6 : 5;
      continue;
    }
    const auto start = position;
    while (position < bytes.size() && bytes[position] == fill) {
      ++position;
    }
    const auto count = position - start;
    const auto header = bytes.subspan(position);
    if (header.size() < 4 || header[0] != (mo ? 0x3c : 1) || header[1] != (mo ? 0x5a : 0x3c) ||
        (header[2] != kDirectory && header[2] != kData && header[2] != kEnd)) {
      // Keep nonstandard records intact, including protection bytes between files.
      if (blocks.empty()) {
        blocks.emplace_back();
      }
      position = std::min(position + 1, bytes.size());
      for (auto value : bytes.subspan(start, position - start)) {
        byte(value);
      }
      continue;
    }
    const bool boundary = header[2] != kData;
    auto& block = blocks.emplace_back();
    block.type = devices::TapeBlockType::PureData;
    if (header[2] == kDirectory && header.size() >= 15) {
      block.add_info(devices::TapeInfo::Program, std::string(header.begin() + 4, header.begin() + 15));
    }
    leader(mo ? (boundary ? 1200 : 300) : (boundary ? 1000 : 0));
    for (std::size_t i = 0; i < std::max<std::size_t>(count, 10); ++i) {
      byte(fill);
    }
    // TO counts data alone. MO's stored length is two larger, wrapping at 256.
    const std::size_t length = 4 + (mo ? (header[3] - 1) & 255 : header[3] + 1);
    for (auto value : header.first(std::min(length, header.size()))) {
      byte(value);
      ++position;
    }
    if (boundary) {
      leader(mo ? 1800 : 1000);
    }
  }
  return blocks;
}
} // namespace vitrine::cores::thomson
