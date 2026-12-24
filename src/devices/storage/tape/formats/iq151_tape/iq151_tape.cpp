// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The signal is the monitor's own (its routine at &F56B with the modulator on the main board): the data are changed at
// a 1 kHz clock's edges and combined with it, so a bit is one wave whose phase says what it is. A character is a start
// bit, seven bits from the lowest, inverted, and a stop bit.

#include "devices/storage/tape/formats/iq151_tape/iq151_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr int kHalfBit = 1750; // 500 us in the deck's periods of 1/3.5 MHz
constexpr int kLeaderBits = 2000;
// The monitor's own pause after a line, 33 of its clock's fiftieths (&F5A2 and &001C): BASIC works on a line and may
// scroll the screen three rows before it reads the next.
constexpr int kLinePauseBits = 660;
constexpr int kPauseMs = 1000;
constexpr std::uint8_t kReturn = 0x0D;
constexpr std::uint8_t kLineFeed = 0x0A;
constexpr std::uint8_t kEscape = 0x1B; // MLOAD's end

class SignalWriter {
public:
  explicit SignalWriter(TapeBlock& block) : block_(block) {}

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

  TapeBlock& block_;
};

int hex_digit(std::uint8_t character) {
  if (character >= '0' && character <= '9') {
    return character - '0';
  }
  return character >= 'A' && character <= 'F' ? character - 'A' + 10 : -1;
}

// A record's bytes: length, address (high byte first), type, data and sum. Empty if it isn't one, or its sum is wrong.
std::vector<std::uint8_t> read_record(std::span<const std::uint8_t> line) {
  constexpr std::size_t kFrame = 5; // all but the data
  std::vector<std::uint8_t> bytes;
  std::uint8_t sum = 0;
  for (std::size_t at = 1; at + 1 < line.size(); at += 2) {
    const int high = hex_digit(line[at]);
    const int low = hex_digit(line[at + 1]);
    if (high < 0 || low < 0) {
      break;
    }
    bytes.push_back(static_cast<std::uint8_t>(high << 4 | low));
    sum = static_cast<std::uint8_t>(sum + bytes.back());
    if (bytes.size() == kFrame + bytes.front()) { // remarks may follow
      return sum == 0 ? bytes : std::vector<std::uint8_t>{};
    }
  }
  return {};
}

// A BASIC program's text begins with a line's number.
bool is_basic_program(std::span<const std::uint8_t> file) {
  const auto first = std::ranges::find_if(
      file, [](std::uint8_t byte) { return byte != kReturn && byte != kLineFeed && byte != ' ' && byte != 0; });
  return first != file.end() && *first >= '0' && *first <= '9';
}

} // namespace

bool is_iq151_text(std::span<const std::uint8_t> file) {
  return !file.empty() && std::ranges::all_of(file, [](std::uint8_t byte) { return byte < 0x80; });
}

std::vector<TapeBlock> read_iq151_text(std::span<const std::uint8_t> file, std::string_view name) {
  if (!is_iq151_text(file)) {
    throw TapeFormatError("Not an IQ 151 recording: it must be a text, a BASIC program or Intel hex");
  }
  TapeBlock block;
  block.type = TapeBlockType::PureData;
  block.add_info(TapeInfo::Title, "Text: " + std::string(name) + ", " + std::to_string(file.size()) + " bytes");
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
    signal.idle(kLinePauseBits);
  }
  if (is_basic_program(file) && std::ranges::find(file, kEscape) == file.end()) {
    signal.write_character(kEscape);
    signal.write_character(kReturn);
  }
  signal.idle(kLinePauseBits);
  block.pause_ms = kPauseMs;
  std::vector<TapeBlock> blocks;
  blocks.push_back(std::move(block));
  return blocks;
}

std::optional<Iq151Code> read_iq151_code(std::span<const std::uint8_t> file) {
  constexpr std::size_t kData = 4; // where a record's data begin
  if (!is_iq151_text(file)) {
    return std::nullopt;
  }
  Iq151Code code;
  std::vector<std::uint8_t> memory(0x10000, 0);
  int first = 0x10000;
  int last = -1;
  auto rest = file;
  while (!rest.empty()) {
    const auto end = std::ranges::find_if(rest, [](std::uint8_t byte) { return byte == kReturn || byte == kLineFeed; });
    const auto length = static_cast<std::size_t>(end - rest.begin());
    const auto line = rest.first(length);
    rest = rest.subspan(std::min(length + 1, rest.size()));
    if (line.empty()) {
      continue;
    }
    const auto record = line[0] == ':' ? read_record(line) : std::vector<std::uint8_t>{};
    if (record.empty()) {
      return std::nullopt;
    }
    const int count = record[0];
    const int address = record[1] << 8 | record[2];
    const int type = record[3];
    if (type == 1 || (type == 0 && count == 0)) { // the last
      code.entry = static_cast<std::uint16_t>(address);
      break;
    }
    if (type != 0) {
      continue;
    }
    code.longest_record = std::max(code.longest_record, static_cast<std::size_t>(count));
    for (int index = 0; index < count; ++index) {
      const int at = (address + index) & 0xFFFF;
      memory[static_cast<std::size_t>(at)] = record[kData + static_cast<std::size_t>(index)];
      first = std::min(first, at);
      last = std::max(last, at);
    }
  }
  if (last < first) {
    return std::nullopt;
  }
  code.start = static_cast<std::uint16_t>(first);
  code.bytes.assign(memory.begin() + first, memory.begin() + last + 1);
  return code;
}

} // namespace vitrine::devices
