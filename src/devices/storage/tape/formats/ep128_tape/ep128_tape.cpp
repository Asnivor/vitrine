// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/ep128_tape/ep128_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>

namespace vitrine::devices {

namespace {

constexpr std::array<std::uint8_t, 8> kMark{0x02, 0x75, 0xCD, 0x72, 0x1C, 0x44, 0x51, 0x26};
constexpr std::size_t kHeader = 4096; // the mark, the samples' size and rate, and the places marked on the tape

std::uint32_t be32(std::span<const std::uint8_t> data, std::size_t at) {
  return static_cast<std::uint32_t>(data[at]) << 24 | static_cast<std::uint32_t>(data[at + 1]) << 16 |
         static_cast<std::uint32_t>(data[at + 2]) << 8 | data[at + 3];
}

} // namespace

bool is_ep128_tape(std::span<const std::uint8_t> data) {
  return data.size() >= kMark.size() && std::ranges::equal(data.first(kMark.size()), kMark);
}

std::vector<TapeBlock> read_ep128_tape(std::span<const std::uint8_t> data) {
  if (!is_ep128_tape(data) || data.size() <= kHeader) {
    throw TapeFormatError("this is not an ep128emu tape");
  }
  const auto bits = be32(data, 8);
  const std::int64_t rate = be32(data, 12);
  if ((bits != 1 && bits != 2 && bits != 4 && bits != 8) || rate < 8000 || rate > 192'000) {
    throw TapeFormatError("the ep128emu tape's header is damaged");
  }
  constexpr std::int64_t kTstatesPerSecond = 3'500'000; // the deck's unit
  const auto samples = data.subspan(kHeader);
  TapeBlock block;
  block.type = TapeBlockType::CswRecording;
  block.set_block_id(0x18);
  // A sample's highest bit is the level; the first sample of a byte is its highest.
  const auto level = [&](std::size_t i) { return (samples[i * bits / 8] >> (7 - i * bits % 8) & 1) != 0; };
  const std::size_t count = samples.size() * 8 / bits;
  bool now = level(0);
  block.initial_level = now;
  std::int64_t given = 0; // T-states so far, by the running total: no pulse's rounding adds up
  for (std::size_t i = 1; i <= count; ++i) {
    if (i < count && level(i) == now) {
      continue;
    }
    const std::int64_t end = static_cast<std::int64_t>(i) * kTstatesPerSecond / rate;
    block.periods.push_back(static_cast<int>(end - given));
    block.levels.push_back(now ? 1 : 0);
    given = end;
    now = !now;
  }
  return {std::move(block)};
}

} // namespace vitrine::devices
