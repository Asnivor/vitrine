// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders: Nigel Barnes
// Derived from: MAME @ db241df3f0 src/lib/formats/aquarius_caq.cpp (the modulation and frame format)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
//
// The .caq modulation: a start bit, eight data bits (MSB first), two stop bits, each bit two cycles of a sine
// wave at 900 Hz for a 0 or 1800 Hz for a 1. Vitrine's deck wants edges rather than a sampled sine, so each cycle
// becomes two half-periods.

#include "cores/aquarius/caq.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::aquarius {

namespace {

// Tape timings are in 3.5 MHz T-states (the deck scales them to the CPU). A bit is two cycles: 900 Hz for a 0
// and 1800 Hz for a 1, so a half-cycle is 1 / (2 f) seconds.
constexpr std::int64_t kTapeHz = 3'500'000;
constexpr int kZeroHalfPeriod = static_cast<int>(kTapeHz / (2 * 900)); // 1944
constexpr int kOneHalfPeriod = static_cast<int>(kTapeHz / (2 * 1800)); // 972
constexpr int kHalfPeriodsPerBit = 4;                                  // two sine cycles
constexpr int kSilenceTStates = static_cast<int>(kTapeHz / 2);         // half a second

// A bit as four half-cycles: high, low, high, low (the phase the encoder starts each bit at).
void add_bit(devices::TapeBlock& block, bool bit) {
  const int half = bit ? kOneHalfPeriod : kZeroHalfPeriod;
  for (int i = 0; i < kHalfPeriodsPerBit; ++i) {
    block.add_period(half, (i & 1) == 0);
  }
}

void add_byte(devices::TapeBlock& block, std::uint8_t value) {
  add_bit(block, false); // start bit
  for (int bit = 7; bit >= 0; --bit) {
    add_bit(block, ((value >> bit) & 1) != 0);
  }
  add_bit(block, true); // stop bit
  add_bit(block, true); // and the second stop bit
}

} // namespace

std::vector<devices::TapeBlock> read_caq(std::span<const std::uint8_t> image, std::string name) {
  devices::TapeBlock block;
  block.type = devices::TapeBlockType::PulseSequence;
  block.add_info(devices::TapeInfo::Title, std::move(name));
  block.add_info(devices::TapeInfo::TextDescription,
                 "Aquarius .caq: 900/1800 Hz, a start bit, eight data bits, two stop bits");

  // The leader and the tail: the recorder's half-second of silence at each end (MAME's put_sample()).
  block.add_period(kSilenceTStates, false);
  for (const std::uint8_t byte : image) {
    add_byte(block, byte);
  }
  block.add_period(kSilenceTStates, false);

  block.data.assign(image.begin(), image.end());
  block.add_info(devices::TapeInfo::DataBytes, std::to_string(block.data.size()));
  return {std::move(block)};
}

} // namespace vitrine::cores::aquarius
