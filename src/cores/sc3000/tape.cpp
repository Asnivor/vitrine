// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0
//               src/lib/formats/sc3000_bit.cpp (the .bit modulation: a 0 is one cycle of 1200 Hz, a 1 is
// two cycles of 2400 Hz, a space a 1/1200 s gap)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/sc3000/tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

namespace vitrine::cores::sc3000 {

namespace {

using devices::TapeBlock;
using devices::TapeBlockType;
using devices::TapeInfo;

constexpr double kTapeHz = 3'500'000.0;
constexpr double kHalf1200 = kTapeHz / 2400.0;
constexpr double kHalf2400 = kTapeHz / 4800.0;
constexpr double kSpace = kTapeHz / 1200.0;

TapeBlock read_bit(std::span<const std::uint8_t> image) {
  TapeBlock block;
  block.type = TapeBlockType::PureData;
  block.add_info(TapeInfo::Title, "SC-3000 .bit tape");
  block.initial_level = false;
  double carry = 0.0;
  bool have_level = false;
  bool last_level = false;
  const auto add = [&](double tstates, bool level) {
    carry += tstates;
    const int whole = static_cast<int>(carry);
    carry -= whole;
    if (whole <= 0) {
      return;
    }
    if (have_level && level == last_level) {
      block.periods.back() += whole;
      return;
    }
    block.add_period(whole, level);
    have_level = true;
    last_level = level;
  };
  add(1.0, false); // the line is at rest low before the first edge
  for (const auto c : image) {
    if (c == '1') {
      for (int i = 0; i < 2; ++i) {
        add(kHalf2400, true);
        add(kHalf2400, false);
      }
    } else if (c == '0') {
      add(kHalf1200, true);
      add(kHalf1200, false);
    } else if (c == ' ') {
      add(kSpace, false);
    }
  }
  return block;
}

} // namespace

bool is_bit_tape(std::span<const std::uint8_t> data) {
  if (data.empty()) {
    return false;
  }
  bool has_bit = false;
  for (const auto c : data) {
    if (c == '0' || c == '1') {
      has_bit = true;
    } else if (c != ' ' && c != '\r' && c != '\n' && c != '\t') {
      return false;
    }
  }
  return has_bit;
}

std::vector<TapeBlock> read_cassette(std::span<const std::uint8_t> image) {
  if (is_bit_tape(image)) {
    return {read_bit(image)};
  }
  return devices::read_tape(image);
}

} // namespace vitrine::cores::sc3000
