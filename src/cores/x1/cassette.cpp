// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Barry Rodewald
// Derived from: MAME src/lib/formats/x1_tap.cpp (packed samples)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/x1/cassette.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::cores::x1 {

std::vector<devices::TapeBlock> read_cassette(std::span<const std::uint8_t> image, std::string_view name) {
  constexpr int kReferenceHz = 3'500'000;
  constexpr int kHeader = 0x28;
  constexpr int kRate = 0x1C;
  constexpr int kBits = 0x20;
  const bool modern = image.size() >= kHeader && std::equal(image.begin(), image.begin() + 4, "TAPE");
  const bool cas = name.ends_with(".cas") || name.ends_with(".CAS");
  if (!modern && !cas && !name.ends_with(".tap") && !name.ends_with(".TAP")) {
    return devices::read_tape(image);
  }
  const auto word = [&](int offset) {
    std::uint32_t value = 0;
    for (int i = 0; i < 4; ++i) {
      value |= static_cast<std::uint32_t>(image[offset + i]) << (8 * i);
    }
    return value;
  };
  if (image.size() < 5) {
    throw std::runtime_error("Incomplete Sharp cassette image.");
  }
  // SATELLITE.cas has runs of 6 and 12 ticks with the level in bit 7.
  // 48 kHz gives the same 125 and 250 us half periods as 8 kHz TAP.
  const auto rate = cas ? 48000u : word(modern ? kRate : 0);
  if (rate < 1000 || rate > 192000) {
    throw std::runtime_error("Invalid Sharp cassette sample rate.");
  }
  const auto data = image.subspan(cas ? 0 : modern ? kHeader : 4);
  const auto count = cas ? data.size() : modern ? std::min<std::size_t>(word(kBits), data.size() * 8) : data.size() * 8;
  std::vector<devices::TapeBlock> blocks;
  std::int64_t time = 0;
  std::int64_t previous = 0;
  for (std::size_t i = 0; i < count; ++i) {
    const auto byte = data[cas ? i : i / 8];
    const bool high = (byte & (cas ? 0x80 : 0x80 >> (i % 8))) != 0;
    time += cas ? byte & 0x7F : 1;
    const auto end = time * kReferenceHz / rate;
    const int duration = static_cast<int>(end - previous);
    previous = end;
    if (duration == 0) {
      continue;
    }
    if (blocks.empty() ||
        (blocks.back().periods.back() >= 4 * kReferenceHz && (blocks.back().levels.back() != 0) != high)) {
      auto& block = blocks.emplace_back();
      block.type = devices::TapeBlockType::DirectRecording;
      block.initial_level = high;
    }
    auto& block = blocks.back();
    if (!block.levels.empty() && (block.levels.back() != 0) == high && block.periods.back() < 300 * kReferenceHz) {
      block.periods.back() += duration;
    } else {
      block.add_period(duration, high);
    }
  }
  return blocks;
}

} // namespace vitrine::cores::x1
