// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The layout is documented by MAME's src/lib/formats/x07_cas.cpp (BSD-3-Clause, Sandro Ronco), and the ROM at E0D7
// writes it so. No code was taken.

#include "devices/storage/tape/formats/x07_tape/x07_tape.h"

#include "devices/storage/tape/formats/fsk_writer.h"

#include <algorithm>
#include <cstddef>
#include <string>

namespace vitrine::devices {
namespace {

constexpr std::uint8_t kMark = 0xD3;
constexpr std::size_t kMarks = 10;

// In 3.5 MHz T-states: a zero is a wave of 1200 Hz and a one two of 2400 Hz.
constexpr FskWriter::Tone kZero{3'500'000 / 2400, 2};
constexpr FskWriter::Tone kOne{3'500'000 / 4800, 4};
constexpr int kStopBits = 3;
constexpr int kLeader = 2400; // ones: 2 s
constexpr int kGap = 300;
constexpr int kEnd = 600;

} // namespace

bool is_x07_tape(std::span<const std::uint8_t> data) {
  return data.size() > kX07HeaderSize &&
         std::ranges::all_of(data.first(kMarks), [](std::uint8_t value) { return value == kMark; });
}

std::vector<TapeBlock> read_x07_tape(std::span<const std::uint8_t> data) {
  if (!is_x07_tape(data)) {
    throw TapeFormatError("Not a Canon X-07 tape file");
  }
  const auto header = data.first(kX07HeaderSize);
  const auto program = data.subspan(kX07HeaderSize);

  std::vector<TapeBlock> blocks(2);
  std::string name;
  for (const std::uint8_t character : header.subspan(kMarks)) {
    if (character >= 0x20 && character < 0x7F) {
      name += static_cast<char>(character);
    }
  }
  blocks[0].add_info(TapeInfo::Program, name);
  blocks[1].add_info(TapeInfo::DataBytes, std::to_string(program.size()) + " bytes");

  const auto write = [](TapeBlock& block, int leader, std::span<const std::uint8_t> bytes) {
    block.type = TapeBlockType::CasData;
    block.data.assign(bytes.begin(), bytes.end());
    FskWriter signal(block, kZero, kOne, kStopBits);
    signal.ones(leader);
    for (const std::uint8_t byte : bytes) {
      signal.byte(byte);
    }
  };
  write(blocks[0], kLeader, header);
  write(blocks[1], kGap, program);
  FskWriter(blocks[1], kZero, kOne, kStopBits).ones(kEnd);
  return blocks;
}

} // namespace vitrine::devices
