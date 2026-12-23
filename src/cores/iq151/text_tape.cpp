// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The signal is the monitor's own (its routine at &F56B with the modulator on the main board): the data are changed at
// a 1 kHz clock's edges and combined with it, so a bit is one wave whose phase says what it is. A character is a start
// bit, seven bits from the lowest, inverted, and a stop bit.

#include "cores/iq151/text_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>

namespace vitrine::cores::iq151 {
namespace {

constexpr int kHalfBit = 1750; // 500 us in the deck's periods of 1/3.5 MHz
constexpr int kLeaderBits = 2000;
constexpr int kLinePauseBits = 500; // BASIC and the monitor work on a line before they read the next
constexpr int kPauseMs = 1000;
constexpr std::uint8_t kReturn = 0x0D;
constexpr std::uint8_t kLineFeed = 0x0A;

class SignalWriter {
public:
  explicit SignalWriter(devices::TapeBlock& block) : block_(block) {}

  void idle(int bits) {
    for (int bit = 0; bit < bits; ++bit) {
      write_bit(false);
    }
  }
  void write_character(std::uint8_t character) {
    write_bit(true);
    for (int bit = 0; bit < 7; ++bit) {
      write_bit(((character >> bit) & 1) == 0);
    }
    write_bit(false);
  }

private:
  void write_bit(bool one) {
    block_.add_period(kHalfBit, !one);
    block_.add_period(kHalfBit, one);
  }

  devices::TapeBlock& block_;
};

} // namespace

bool is_text(std::span<const std::uint8_t> file) {
  return !file.empty() && std::ranges::all_of(file, [](std::uint8_t byte) { return byte < 0x80; });
}

std::vector<devices::TapeBlock> read_text_tape(std::span<const std::uint8_t> file, std::string_view name) {
  if (!is_text(file)) {
    throw devices::TapeFormatError("Not an IQ 151 recording: it must be a text, a BASIC program or Intel hex");
  }
  devices::TapeBlock block;
  block.type = devices::TapeBlockType::PureData;
  block.add_info(devices::TapeInfo::Title, "Text: " + std::string(name) + ", " + std::to_string(file.size()) + " bytes");
  SignalWriter signal(block);
  signal.idle(kLeaderBits);
  bool line_open = false;
  for (const std::uint8_t byte : file) {
    if (byte == kReturn || byte == kLineFeed) {
      if (line_open) {
        signal.write_character(kReturn);
        signal.idle(kLinePauseBits);
      }
      line_open = false;
      continue;
    }
    signal.write_character(byte);
    line_open = true;
  }
  if (line_open) {
    signal.write_character(kReturn);
  }
  signal.idle(kLinePauseBits);
  block.pause_ms = kPauseMs;
  return {std::move(block)};
}

} // namespace vitrine::cores::iq151
