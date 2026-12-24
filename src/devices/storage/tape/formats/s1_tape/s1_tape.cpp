// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/s1_tape/s1_tape.h"

#include "devices/storage/tape/formats/fsk_writer.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr std::array<std::uint8_t, 4> kHeaderMarks = {0x01, 0x3C, 0x00, 20};
constexpr std::size_t kHeaderWithin = 4096; // characters from the start

constexpr int kTicksPerSecond = 3'500'000;
constexpr int kSlowBaud = 600;
constexpr int kLevelsPerSecond = 4800;
constexpr FskWriter::Tone kOne{kTicksPerSecond / 4800, 8};
constexpr FskWriter::Tone kZero{kTicksPerSecond / 2400, 4};
constexpr FskWriter::Tone kFastOne{kOne.half_wave, kOne.count / 2};
constexpr FskWriter::Tone kFastZero{kZero.half_wave, kZero.count / 2};
constexpr int kStopBits = 2;
constexpr std::size_t kLeastSilence = 30; // zeros on end: more than any byte has

bool is_line_end(std::uint8_t character) { return character == '\r' || character == '\n'; }

// The bits without the line ends; none if there is any other character.
std::vector<bool> bits_of(std::span<const std::uint8_t> image) {
  std::vector<bool> bits;
  bits.reserve(image.size());
  for (const std::uint8_t character : image) {
    if (character == '0' || character == '1') {
      bits.push_back(character == '1');
    } else if (!is_line_end(character)) {
      return {};
    }
  }
  return bits;
}

// The bytes in some bits: a zero, eight bits from the lowest, and at least a one.
std::vector<std::uint8_t> bytes_of(const std::vector<bool>& bits, std::size_t from, std::size_t to) {
  constexpr std::size_t kDataBits = 8;
  std::vector<std::uint8_t> bytes;
  std::size_t at = from;
  while (at + kDataBits + 1 < to) {
    if (bits[at]) {
      ++at;
      continue;
    }
    int value = 0;
    for (std::size_t number = 0; number < kDataBits; ++number) {
      value |= bits[at + 1 + number] ? 1 << number : 0;
    }
    bytes.push_back(static_cast<std::uint8_t>(value));
    at += kDataBits + 1;
  }
  return bytes;
}

// What a BASIC program in the bytes says of the speed of what follows it: MOTOR ,1 is 1200 baud and MOTOR ,0 is 600.
std::optional<bool> speed_set_by(const std::vector<std::uint8_t>& bytes) {
  constexpr std::string_view kStatement = "MOTOR";
  std::string text;
  for (const std::uint8_t value : bytes) {
    if (value != ' ') {
      text += static_cast<char>(value);
    }
  }
  std::optional<bool> fast;
  for (std::size_t at = text.find(kStatement); at != std::string::npos; at = text.find(kStatement, at + 1)) {
    std::size_t comma = at + kStatement.size();
    if (comma < text.size() && (text[comma] == '0' || text[comma] == '1')) { // the motor itself
      ++comma;
    }
    if (comma + 1 < text.size() && text[comma] == ',' && (text[comma + 1] == '0' || text[comma + 1] == '1')) {
      fast = text[comma + 1] == '1';
    }
  }
  return fast;
}

std::size_t end_of_run(const std::vector<bool>& bits, std::size_t at) {
  const auto start = bits.begin() + static_cast<std::ptrdiff_t>(at);
  return static_cast<std::size_t>(std::find(start, bits.end(), !bits[at]) - bits.begin());
}

} // namespace

bool is_s1_bits(std::span<const std::uint8_t> image) {
  const auto bits = bits_of(image.first(std::min(image.size(), kHeaderWithin)));
  const auto bytes = bytes_of(bits, 0, bits.size());
  return std::search(bytes.begin(), bytes.end(), kHeaderMarks.begin(), kHeaderMarks.end()) != bytes.end();
}

bool is_s1_levels(std::span<const std::uint8_t> image) {
  constexpr std::string_view kLevels = "01HL";
  bool any = false;
  for (const std::uint8_t character : image) {
    const bool level = kLevels.find(static_cast<char>(character)) != std::string_view::npos;
    if (!level && !is_line_end(character)) {
      return false;
    }
    any = any || level;
  }
  return any;
}

std::vector<TapeBlock> read_s1_bits(std::span<const std::uint8_t> image) {
  const auto bits = bits_of(image);
  if (bits.empty()) {
    throw TapeFormatError("Not an S1 tape's bits: it has other characters than 0 and 1");
  }
  std::vector<TapeBlock> blocks;
  bool fast = false;
  std::size_t at = 0;
  while (at < bits.size()) {
    TapeBlock block;
    block.type = TapeBlockType::PureData;
    FskWriter signal(block, fast ? kFastZero : kZero, fast ? kFastOne : kOne, kStopBits);
    const std::size_t start = at;
    std::size_t silence = 0;
    while (at < bits.size() && silence == 0) {
      const std::size_t end = end_of_run(bits, at);
      if (!bits[at] && end - at >= kLeastSilence) {
        silence = end - at;
        break;
      }
      for (; at < end; ++at) {
        signal.bit(bits[at]);
      }
    }
    block.data = bytes_of(bits, start, at);
    fast = speed_set_by(block.data).value_or(fast);
    if (silence > 0) {
      block.add_period(static_cast<int>(static_cast<std::int64_t>(silence) * kTicksPerSecond / kSlowBaud), false);
      at += silence;
    }
    blocks.push_back(std::move(block));
  }
  return blocks;
}

std::vector<TapeBlock> read_s1_levels(std::span<const std::uint8_t> image) {
  if (!is_s1_levels(image)) {
    throw TapeFormatError("Not an S1 tape's levels: it has other characters than 0, 1, L and H");
  }
  TapeBlock block;
  block.type = TapeBlockType::DirectRecording;
  std::int64_t samples = 0;
  std::int64_t edge = 0; // in the formats' clock
  int length = 0;
  bool high = false;
  const auto end_half_wave = [&] {
    if (length == 0) {
      return;
    }
    samples += length;
    const std::int64_t next = samples * kTicksPerSecond / kLevelsPerSecond;
    block.add_period(static_cast<int>(next - edge), high);
    edge = next;
    length = 0;
  };
  for (const std::uint8_t character : image) {
    if (is_line_end(character)) {
      continue;
    }
    const bool level = character == '1' || character == 'H';
    if (level != high) {
      end_half_wave();
      high = level;
    }
    ++length;
  }
  end_half_wave();
  std::vector<TapeBlock> blocks;
  blocks.push_back(std::move(block));
  return blocks;
}

} // namespace vitrine::devices
