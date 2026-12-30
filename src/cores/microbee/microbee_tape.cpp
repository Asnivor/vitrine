// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Robbbert
// Derived from: MAME @ db241df3f0
//               src/mame/ausnz/mbee.cpp, mbee.h, mbee_m.cpp, mbee_v.cpp and src/lib/formats/mbee_cas.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/microbee/microbee_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <cctype>
#include <string>

namespace vitrine::cores::microbee {

namespace {

// The sample grid MAME's mbee_cas.cpp uses (9600 Hz), written as periods in 3.5 MHz T-states.
constexpr std::int64_t kTapeTstatesPerSecond = 3'500'000;
constexpr std::int64_t kSampleRate = 9600;

class Wave {
public:
  void half(int samples, bool level) {
    samples_ += samples;
    const std::int64_t tstates = (samples_ * kTapeTstatesPerSecond + kSampleRate / 2) / kSampleRate;
    const int period = static_cast<int>(tstates - last_tstates_);
    last_tstates_ = tstates;
    if (period > 0) {
      block_.add_period(period, level);
    }
  }

  void bit(bool one, bool fast) {
    if (one) {
      // 2400 Hz: two cycles at 1200 baud, eight at 300
      const int cycles = fast ? 2 : 8;
      for (int i = 0; i < cycles; ++i) {
        half(2, false);
        half(2, true);
      }
    } else {
      // 1200 Hz: one cycle at 1200 baud, four at 300
      const int cycles = fast ? 1 : 4;
      for (int i = 0; i < cycles; ++i) {
        half(4, false);
        half(4, true);
      }
    }
  }

  void byte(std::uint8_t value, bool fast) {
    bit(false, fast);  // start
    for (int i = 0; i < 8; ++i) {
      bit(((value >> i) & 1) != 0, fast);
    }
    bit(true, fast);  // two stop bits
    bit(true, fast);
  }

  [[nodiscard]] devices::TapeBlock& block() { return block_; }

private:
  devices::TapeBlock block_;
  std::int64_t samples_ = 0;
  std::int64_t last_tstates_ = 0;
};

std::string header_name(std::span<const std::uint8_t> header) {
  std::string name;
  for (std::size_t i = 1; i < 7 && i < header.size(); ++i) {
    const auto character = header[i];
    if (character >= 0x20 && character < 0x7F) {
      name.push_back(static_cast<char>(character));
    }
  }
  while (!name.empty() && name.back() == ' ') {
    name.pop_back();
  }
  return name;
}

} // namespace

bool is_microbee_tap(std::span<const std::uint8_t> data) {
  auto starts = [&](std::string_view s) {
    return data.size() >= s.size() && std::equal(s.begin(), s.end(), data.begin());
  };
  return starts("MBEE") || starts("TAP_DGOS_MBEE");
}

std::vector<devices::TapeBlock> read_microbee_tap(std::span<const std::uint8_t> data) {
  std::vector<devices::TapeBlock> blocks;
  std::size_t at = 0;
  // The ID string ends at the first zero, which is also the leader's first zero byte.
  while (at < data.size() && data[at] != 0) {
    ++at;
  }
  if (at >= data.size()) {
    throw devices::TapeFormatError("not a Microbee TAP: no ID string");
  }
  while (at < data.size()) {
    Wave wave;
    while (at < data.size() && data[at] == 0) {
      wave.byte(0, false);
      ++at;
    }
    if (at >= data.size()) {
      break;  // a trailing leader with no program
    }
    if (data[at] != 1) {
      break;
    }
    if (at + 18 > data.size()) {
      throw devices::TapeFormatError("the Microbee TAP is truncated in a header");
    }
    const auto header = data.subspan(at, 18);
    const std::size_t remainder = header[8];
    const std::size_t whole_blocks = header[9];
    const std::size_t length = remainder + whole_blocks * 256;
    const bool data_fast = header[14] != 0;
    for (std::size_t i = 0; i < 18; ++i) {
      wave.byte(header[i], false);
    }
    at += 18;
    const std::size_t payload = length + whole_blocks + 1;
    if (at + payload > data.size()) {
      throw devices::TapeFormatError("the Microbee TAP is truncated in a program");
    }
    for (std::size_t i = 0; i < payload; ++i) {
      wave.byte(data[at + i], data_fast);
    }
    at += payload;
    auto& block = wave.block();
    block.type = devices::TapeBlockType::DirectRecording;
    block.initial_level = false;
    const std::string name = header_name(header);
    if (!name.empty()) {
      block.add_info(devices::TapeInfo::Title, name);
    }
    const char type = static_cast<char>(header[7]);
    if (std::isprint(static_cast<unsigned char>(type)) != 0) {
      block.add_info(devices::TapeInfo::Type,
                     type == 'M' ? "Machine language" : type == 'B' ? "BASIC" : std::string(1, type));
    }
    block.add_info(devices::TapeInfo::DataLength, std::to_string(length));
    blocks.push_back(std::move(block));
  }
  if (blocks.empty()) {
    throw devices::TapeFormatError("the Microbee TAP holds no programs");
  }
  return blocks;
}

} // namespace vitrine::cores::microbee
