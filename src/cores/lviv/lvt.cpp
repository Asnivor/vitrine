// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The .lvt layout is documented by MAME's reader of it (src/lib/formats/lviv_lvt.cpp, BSD-3-Clause, Krzysztof
// Strzecha); the signal's lengths are those the machine's own ROM writes.

#include "cores/lviv/lvt.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <cstddef>
#include <string>

namespace vitrine::cores::lviv {
namespace {

constexpr std::string_view kSignature = "LVOV/2.0/";
constexpr std::size_t kNameSize = 6;
constexpr std::size_t kHeaderSize = kSignature.size() + 1 + kNameSize;

// The ROM's delay loops at &E2D2, which at 20/9 MHz give half waves of 1398 and 680 states, in the deck's periods of
// 1/3.5 MHz.
constexpr int kLongHalfWave = 2202;
constexpr int kShortHalfWave = 1071;
constexpr int kHeaderLeaderBits = 5120;
constexpr int kDataLeaderBits = 1280;
constexpr int kPauseMs = 1415;
constexpr int kTypeRepeats = 10;

class SignalWriter {
public:
  explicit SignalWriter(devices::TapeBlock& block) : block_(block) {}

  void leader(int bits) {
    for (int bit = 0; bit < bits; ++bit) {
      write_bit(true);
    }
  }

  void write_byte(std::uint8_t value) {
    write_bit(false);
    for (int bit = 0; bit < 8; ++bit) {
      write_bit(((value >> bit) & 1) != 0);
    }
    write_bit(true);
    write_bit(true);
  }

private:
  void write_bit(bool one) {
    const int waves = one ? 2 : 1;
    const int half = one ? kShortHalfWave : kLongHalfWave;
    for (int wave = 0; wave < waves; ++wave) {
      block_.add_period(half, false);
      block_.add_period(half, true);
    }
  }

  devices::TapeBlock& block_;
};

const char* kind_of(std::uint8_t type) {
  switch (type) {
  case Recording::kMachineCode:
    return "machine code";
  case Recording::kBasic:
    return "BASIC";
  default:
    return "text";
  }
}

} // namespace

Recording read_lvt(std::span<const std::uint8_t> image) {
  if (image.size() <= kHeaderSize || !std::equal(kSignature.begin(), kSignature.end(), image.begin())) {
    throw devices::TapeFormatError("Not a PK-01 Lviv recording (.lvt): it doesn't begin with LVOV/2.0/");
  }
  Recording recording;
  recording.type = image[kSignature.size()];
  const auto name = image.subspan(kSignature.size() + 1, kNameSize);
  recording.name.assign(name.begin(), name.end());
  recording.data.assign(image.begin() + kHeaderSize, image.end());
  return recording;
}

std::vector<devices::TapeBlock> tape_blocks(const Recording& recording) {
  std::vector<devices::TapeBlock> blocks(2);
  devices::TapeBlock& header = blocks[0];
  header.type = devices::TapeBlockType::PureData;
  header.add_info(devices::TapeInfo::Title, "Header: " + recording.name + ", " + kind_of(recording.type));
  SignalWriter header_signal(header);
  header_signal.leader(kHeaderLeaderBits);
  for (int repeat = 0; repeat < kTypeRepeats; ++repeat) {
    header_signal.write_byte(recording.type);
  }
  for (const char character : recording.name) {
    header_signal.write_byte(static_cast<std::uint8_t>(character));
  }
  header.pause_ms = kPauseMs;

  devices::TapeBlock& data = blocks[1];
  data.type = devices::TapeBlockType::PureData;
  data.add_info(devices::TapeInfo::Title,
                "Data: " + recording.name + ", " + std::to_string(recording.data.size()) + " bytes");
  SignalWriter data_signal(data);
  data_signal.leader(kDataLeaderBits);
  for (const std::uint8_t value : recording.data) {
    data_signal.write_byte(value);
  }
  data.pause_ms = kPauseMs;
  return blocks;
}

} // namespace vitrine::cores::lviv
