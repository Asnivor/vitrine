// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Nathan Woods
// Derived from: MAME src/lib/formats/mz_cas.cpp (MZ700_PARAMS and Sharp PWM)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/mz/cassette.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <bit>

namespace vitrine::cores::mz {
namespace {
constexpr int kHeader = 128;
constexpr int kSizeOffset = 18;
constexpr int kSampleHz = 4400;
constexpr int kDeckHz = 3'500'000;
constexpr int kHeaderGap = 22000;
constexpr int kDataGap = 11000;
constexpr int kRepeatGap = 256;

// The tape mark ends with a long pulse. Each byte starts with another,
// even the first byte of the header. Both copies carry a count of set bits.
devices::TapeBlock encode(std::span<const std::uint8_t> bytes, bool header) {
  devices::TapeBlock block;
  block.type = devices::TapeBlockType::PureData;
  block.data.assign(bytes.begin(), bytes.end());
  block.add_info(devices::TapeInfo::Title, header ? "Sharp header" : "Sharp data");
  const auto pulse = [&](bool one) {
    const int half = (one ? 2 : 1) * kDeckHz / kSampleHz;
    block.add_period(half, true);
    block.add_period(half, false);
  };
  const auto repeat = [&](bool one, int count) {
    for (int index = 0; index < count; ++index) {
      pulse(one);
    }
  };
  const auto byte = [&](int value) {
    pulse(true);
    for (int bit = 7; bit >= 0; --bit) {
      pulse((value & (1 << bit)) != 0);
    }
  };
  repeat(false, header ? kHeaderGap : kDataGap);
  const int mark = header ? 40 : 20;
  repeat(true, mark);
  repeat(false, mark);
  pulse(true);
  for (int copy = 0; copy < 2; ++copy) {
    if (copy == 1) {
      repeat(false, kRepeatGap);
    }
    int checksum = 0;
    for (auto value : bytes) {
      byte(value);
      checksum += std::popcount(value);
    }
    byte(checksum >> 8);
    byte(checksum);
    pulse(true);
  }
  block.add_period(8000 * (kDeckHz / kSampleHz), false);
  return block;
}
} // namespace

std::vector<devices::TapeBlock> read_cassette(std::span<const std::uint8_t> image) {
  if (devices::is_wav(image) || devices::is_csw(image)) {
    return devices::read_tape(image);
  }
  std::vector<devices::TapeBlock> blocks;
  while (image.size() >= kHeader) {
    const auto size = devices::tape_detail::word(image, kSizeOffset);
    if (size > image.size() - kHeader || size == 0) {
      throw devices::TapeFormatError("Invalid Sharp cassette file length");
    }
    blocks.push_back(encode(image.first(kHeader), true));
    blocks.push_back(encode(image.subspan(kHeader, size), false));
    image = image.subspan(kHeader + size);
  }
  if (blocks.empty()) {
    throw devices::TapeFormatError("Missing Sharp cassette header");
  }
  return blocks;
}

} // namespace vitrine::cores::mz
