// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Wilbert Pol
// Derived from: MAME @ db241df3f0 src/lib/formats/cgen_cas.cpp and cgen_cas.h (the three image forms, the
//               &AA leader made up before the &66 sync, and the bit encoding)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
// The Colour Genie's .cas tape, from MAME's cgen_cas.cpp (BSD-3-Clause, Wilbert Pol): the three
// forms the tapes come in, the 256 bytes of &AA leader MAME puts before a bare image, and the bit
// encoding (a level change at each bit boundary, and another in the middle of a 1). Samples are
// 1/2400 s; periods are converted to the tape framework's 3.5 MHz T-states with a carried
// remainder, so a long tape does not drift.

#include "cores/cgenie/tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <cstring>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace vitrine::cores::cgenie {

namespace {

constexpr int kSampleHz = 2400;
constexpr int kTapeHz = 3'500'000;
constexpr char kHeader[] = "Colour Genie - Virtual Tape File";
constexpr std::uint8_t kSync = 0x66;
constexpr std::uint8_t kLeader = 0xAA;

class Builder {
public:
  // One more 2400 Hz sample of a level.
  void add_sample(bool level) {
    if (!runs_.empty() && runs_.back().second == level) {
      ++runs_.back().first;
      return;
    }
    runs_.emplace_back(1, level);
  }
  [[nodiscard]] devices::TapeBlock block(std::size_t bytes) const {
    devices::TapeBlock block;
    block.type = devices::TapeBlockType::CasData;
    block.initial_level = false;
    block.add_info(devices::TapeInfo::DataBytes, std::to_string(bytes));
    block.add_info(devices::TapeInfo::Title, "Colour Genie data");
    long long from_samples = 0;
    for (const auto& [samples, level] : runs_) {
      const long long to_samples = from_samples + samples;
      // 3500000/2400 = 1458 1/3 T-states a sample, rounded across the whole run.
      const long long from = (from_samples * kTapeHz + kSampleHz / 2) / kSampleHz;
      const long long to = (to_samples * kTapeHz + kSampleHz / 2) / kSampleHz;
      block.add_period(static_cast<int>(to - from), level);
      from_samples = to_samples;
    }
    return block;
  }

private:
  std::vector<std::pair<int, bool>> runs_;
};

// One byte, most significant bit first. Each bit is two 2400 Hz samples (so 1200 baud): the level
// changes at the bit boundary and is sampled again half a bit later, where a 1 changes it once more.
// A 0 is therefore two samples of one level (an 833 us cell) and a 1 two samples of opposite levels
// (two 416 us pulses). (MAME's encoder writes only the boundary sample and lets the next bit's
// boundary follow, which halves a 0's cell; its own note says the format does not work.)
void output_byte(Builder& b, bool& level, std::uint8_t data) {
  for (int bit = 0; bit < 8; ++bit) {
    level = !level;
    b.add_sample(level); // the boundary
    if ((data & 0x80) != 0) {
      level = !level; // the middle of a 1
    }
    b.add_sample(level); // half a bit later
    data = static_cast<std::uint8_t>(data << 1);
  }
}

// The data's first byte, after the optional header, or nullopt if it is not a Colour Genie image.
std::optional<std::size_t> data_start(std::span<const std::uint8_t> data) {
  std::size_t pos = 0;
  if (data.size() >= sizeof(kHeader) - 1 && std::memcmp(data.data(), kHeader, sizeof(kHeader) - 1) == 0) {
    while (pos < data.size() && data[pos] != 0) {
      ++pos;
    }
    if (pos >= data.size()) {
      return std::nullopt;
    }
    ++pos; // the terminating NUL
  }
  if (pos >= data.size()) {
    return std::nullopt;
  }
  // The beginning of a tape file: the &66 sync at once, or after the 255-byte &AA leader.
  if (data[pos] == kSync) {
    return pos;
  }
  if (pos + 0xFF < data.size() && data[pos + 0xFF] == kSync) {
    return pos;
  }
  return std::nullopt;
}

} // namespace

bool is_cgenie_cas(std::span<const std::uint8_t> data) { return data_start(data).has_value(); }

std::vector<devices::TapeBlock> read_cgenie_cas(std::span<const std::uint8_t> data) {
  const auto start = data_start(data);
  if (!start.has_value()) {
    throw devices::TapeFormatError("Not a Colour Genie .cas tape: no &66 sync or header");
  }
  Builder b;
  bool level = false; // MAME's encoder starts at 0
  // A lead-in of silence, so the ROM's first edge is the leader's first bit and its byte framing
  // starts on a bit boundary (without it the first read catches the middle of the first bit and
  // every byte comes out shifted one bit: the leader reads &55 and the &66 sync is lost).
  for (int i = 0; i < 4; ++i) {
    b.add_sample(false);
  }
  // A bare image gets MAME's 256 bytes of &AA leader: the ROM's reader needs one to lock onto.
  if (data[*start] == kSync) {
    for (int i = 0; i < 256; ++i) {
      output_byte(b, level, kLeader);
    }
  }
  std::size_t i = *start;
  while (i < data.size()) {
    output_byte(b, level, data[i]);
    ++i;
  }
  output_byte(b, level, 0x00); // MAME's trailer byte
  return {b.block(data.size() - *start)};
}

} // namespace vitrine::cores::cgenie
