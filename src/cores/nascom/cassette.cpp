// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Dirk Best, Paul Danials
// Derived from: MAME @ db241df3f0 src/mame/nascom/nascom1.cpp (the Nascom 1 pulse modulation and the Nascom 2
//               Kansas City modulator clocks)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/nascom/cassette.h"

#include <string>

namespace vitrine::cores::nascom {

namespace {

using devices::TapeBlock;
using devices::TapeBlockType;
using devices::TapeInfo;

// One 16x UART clock in the tape framework's 3.5 MHz T-states. The Nascom 1 clock is 3906.25 Hz at
// a 2 MHz CPU (512 CPU cycles = 896 T-states); the Nascom 2 clock is 19230.77 Hz at 4 MHz (208 CPU
// cycles = 182 T-states). The two half-wave lengths are four and eight ticks of that clock.
constexpr int kNascom1TickTstates = 896;
constexpr int kNascom2HalfOneTstates = 728;  // four 182-T-state ticks: 2400 Hz at 4 MHz
constexpr int kNascom2HalfZeroTstates = 1456; // eight ticks: 1200 Hz

void append_bit(TapeBlock& block, bool one, bool nascom2, bool baud1200) {
  if (!nascom2) {
    if (!one) {
      block.add_period(16 * kNascom1TickTstates, true);
      return;
    }
    bool level = true;
    for (int tick = 0; tick < 16; ++tick) {
      block.add_period(kNascom1TickTstates, level);
      level = !level;
    }
    return;
  }
  const int half = one ? kNascom2HalfOneTstates : kNascom2HalfZeroTstates;
  const int halves = baud1200 ? (one ? 4 : 2) : (one ? 16 : 8);
  bool level = true;
  for (int index = 0; index < halves; ++index) {
    block.add_period(half, level);
    level = !level;
  }
}

void append_byte(TapeBlock& block, std::uint8_t value, bool nascom2, bool baud1200) {
  append_bit(block, false, nascom2, baud1200);  // start bit
  for (int bit = 0; bit < 8; ++bit) {
    append_bit(block, ((value >> bit) & 1U) != 0, nascom2, baud1200);
  }
  append_bit(block, true, nascom2, baud1200);  // stop bit
}

TapeBlock record_block(const CasBlock& block, bool nascom2, bool baud1200) {
  TapeBlock tape;
  tape.type = TapeBlockType::StandardSpeedData;
  tape.set_block_id(static_cast<int>(TapeBlockType::StandardSpeedData));
  tape.add_info(TapeInfo::Title, "Nascom block " + std::to_string(block.number));
  tape.add_info(TapeInfo::DataLength, std::to_string(block.data.size()));
  std::vector<std::uint8_t> bytes;
  bytes.reserve(9 + block.data.size() + 1);
  bytes.insert(bytes.end(), {0xFF, 0xFF, 0xFF, 0xFF});
  bytes.push_back(static_cast<std::uint8_t>(block.address & 0xFF));
  bytes.push_back(static_cast<std::uint8_t>(block.address >> 8));
  bytes.push_back(block.length_byte);
  bytes.push_back(block.number);
  bytes.push_back(block.header_checksum);
  bytes.insert(bytes.end(), block.data.begin(), block.data.end());
  bytes.push_back(block.data_checksum);
  tape.data = block.data;
  append_serial(tape, bytes, nascom2, baud1200);
  // A short closing gap so the UART's stop-bit clock still runs after the last byte.
  tape.add_period(20'000, false);
  return tape;
}

} // namespace

void append_serial(TapeBlock& block, std::span<const std::uint8_t> bytes, bool nascom2, bool baud1200) {
  for (const std::uint8_t value : bytes) {
    append_byte(block, value, nascom2, baud1200);
  }
}

std::vector<TapeBlock> cas_to_tape(const std::vector<CasBlock>& blocks, bool nascom2, bool baud1200) {
  std::vector<TapeBlock> tape;
  tape.reserve(blocks.size());
  for (const auto& block : blocks) {
    tape.push_back(record_block(block, nascom2, baud1200));
  }
  return tape;
}

} // namespace vitrine::cores::nascom
