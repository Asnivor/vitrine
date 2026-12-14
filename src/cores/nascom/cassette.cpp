// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Dirk Best, Paul Danials
// Derived from: MAME src/mame/nascom/nascom1.cpp (the Nascom 1 pulse modulation and the Nascom 2
//               Kansas City modulator clocks)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/nascom/cassette.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>

namespace vitrine::cores::nascom {

namespace {

using devices::TapeBlock;
using devices::TapeBlockType;
using devices::TapeInfo;

constexpr std::uint32_t kSync = 0xFFFFFFFFu;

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

std::vector<CasBlock> read_cas(std::span<const std::uint8_t> image) {
  const auto valid_at = [&](std::size_t at) {
    if (at + 9 > image.size() || image[at] != 0xFF || image[at + 1] != 0xFF || image[at + 2] != 0xFF ||
        image[at + 3] != 0xFF) {
      return false;
    }
    const auto header = image.subspan(at + 4, 5);
    std::uint8_t sum = 0;
    for (int index = 0; index < 4; ++index) {
      sum = static_cast<std::uint8_t>(sum + header[static_cast<std::size_t>(index)]);
    }
    if (sum != header[4]) {
      return false;
    }
    const std::size_t length = header[2] == 0 ? 256 : header[2];
    if (at + 9 + length + 1 > image.size()) {
      return false;
    }
    std::uint8_t data_sum = 0;
    for (std::size_t index = 0; index < length; ++index) {
      data_sum = static_cast<std::uint8_t>(data_sum + image[at + 9 + index]);
    }
    return data_sum == image[at + 9 + length];
  };

  std::size_t at = 0;
  while (at + 9 <= image.size() && !valid_at(at)) {
    ++at;
  }
  if (at + 9 > image.size()) {
    throw devices::TapeFormatError("Not a Nascom cassette image: no tape record found");
  }
  std::vector<CasBlock> blocks;
  while (at + 9 <= image.size() && valid_at(at)) {
    const auto header = image.subspan(at + 4, 5);
    CasBlock block;
    block.address = static_cast<std::uint16_t>(header[0] | (header[1] << 8));
    block.length_byte = header[2];
    block.number = header[3];
    block.header_checksum = header[4];
    const std::size_t length = block.length_byte == 0 ? 256 : block.length_byte;
    block.data.assign(image.begin() + static_cast<std::ptrdiff_t>(at + 9),
                      image.begin() + static_cast<std::ptrdiff_t>(at + 9 + length));
    block.data_checksum = image[at + 9 + length];
    blocks.push_back(std::move(block));
    // Between records the file keeps a short run of zero bytes; the last record is followed by the
    // emulator's optional auto-run command instead.
    at += 9 + length + 1;
    while (at < image.size() && image[at] == 0x00) {
      ++at;
    }
    if (at + 9 > image.size() || !valid_at(at)) {
      break;
    }
  }
  if (blocks.empty()) {
    throw devices::TapeFormatError("Not a Nascom cassette image");
  }
  return blocks;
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
