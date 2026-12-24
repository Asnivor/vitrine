// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The signal and the header are those the JR-100's ROM records, measured by running it: see the README.

#include "devices/storage/tape/formats/jr100_prg/jr100_prg.h"

#include "devices/storage/tape/formats/fsk_writer.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <utility>

namespace vitrine::devices {

namespace {

constexpr std::array<std::uint8_t, 4> kMagic = {'P', 'R', 'O', 'G'};
constexpr std::uint32_t kVersion = 1;
constexpr std::size_t kVersionAt = 4;
constexpr std::size_t kNameLengthAt = 8;
constexpr std::size_t kNameAt = 12;
constexpr std::size_t kFieldsAfterName = 12; // the address, the length and whether it is machine code
constexpr std::size_t kLongestName = 256;
constexpr std::uint32_t kAddressSpace = 0x10000;

// The header block on a tape.
constexpr std::size_t kTapeName = 16;
constexpr std::size_t kHeaderSize = 32;
constexpr std::size_t kAddressAt = 16;
constexpr std::size_t kLengthAt = 18;
constexpr std::size_t kTypeAt = 20;
constexpr std::uint8_t kMachineCodeType = 0x4D;
constexpr int kHeaderLeader = 4080; // ones
constexpr int kDataLeader = 255;
constexpr int kDataTrailer = 255;

// Half waves in the tape formats' clock of 3.5 MHz. The machine's VIA shifts a half wave of a one out every 190 cycles
// of 894886 Hz.
constexpr double kTicksPerCycle = 3'500'000.0 * 16 / 14'318'180;
constexpr FskWriter::Tone kOne{static_cast<int>(190 * kTicksPerCycle + 0.5), 8};
constexpr FskWriter::Tone kZero{static_cast<int>(380 * kTicksPerCycle + 0.5), 4};
constexpr int kStopBits = 2;

std::uint32_t long_at(std::span<const std::uint8_t> image, std::size_t at) {
  return static_cast<std::uint32_t>(image[at] | (image[at + 1] << 8) | (image[at + 2] << 16)) |
         (static_cast<std::uint32_t>(image[at + 3]) << 24);
}

// The bytes and their sum.
void write_block(FskWriter& signal, std::span<const std::uint8_t> values) {
  int sum = 0;
  for (const std::uint8_t value : values) {
    signal.byte(value);
    sum += value;
  }
  signal.byte(static_cast<std::uint8_t>(sum & 0xFF));
}

} // namespace

bool is_jr100_prg(std::span<const std::uint8_t> image) {
  if (image.size() < kNameAt || !std::equal(kMagic.begin(), kMagic.end(), image.begin()) ||
      long_at(image, kVersionAt) != kVersion) {
    return false;
  }
  const std::uint32_t name_length = long_at(image, kNameLengthAt);
  if (name_length > kLongestName || image.size() < kNameAt + name_length + kFieldsAfterName) {
    return false;
  }
  const std::size_t fields = kNameAt + name_length;
  const std::uint32_t address = long_at(image, fields);
  const std::uint32_t length = long_at(image, fields + 4);
  return length != 0 && address < kAddressSpace && length <= kAddressSpace - address &&
         image.size() - fields - kFieldsAfterName >= length;
}

Jr100Program read_jr100_prg(std::span<const std::uint8_t> image) {
  if (!is_jr100_prg(image)) {
    throw TapeFormatError("Not a JR-100 program: it needs PROG, version 1, and as many bytes as it says");
  }
  const std::size_t name_length = long_at(image, kNameLengthAt);
  const std::size_t fields = kNameAt + name_length;
  const auto data = image.subspan(fields + kFieldsAfterName, long_at(image, fields + 4));
  Jr100Program program;
  for (const std::uint8_t character : image.subspan(kNameAt, name_length)) {
    if (character >= 0x20 && character < 0x7F) {
      program.name += static_cast<char>(character);
    }
  }
  program.address = static_cast<std::uint16_t>(long_at(image, fields));
  program.machine_code = long_at(image, fields + 8) != 0;
  program.data.assign(data.begin(), data.end());
  return program;
}

std::vector<TapeBlock> jr100_tape_blocks(const Jr100Program& program) {
  std::array<std::uint8_t, kHeaderSize> header{};
  const std::size_t name_length = std::min(program.name.size(), kTapeName - 1);
  std::copy_n(program.name.begin(), name_length, header.begin());
  header[kAddressAt] = static_cast<std::uint8_t>(program.address >> 8);
  header[kAddressAt + 1] = static_cast<std::uint8_t>(program.address & 0xFF);
  header[kLengthAt] = static_cast<std::uint8_t>((program.data.size() >> 8) & 0xFF);
  header[kLengthAt + 1] = static_cast<std::uint8_t>(program.data.size() & 0xFF);
  header[kTypeAt] = program.machine_code ? kMachineCodeType : std::uint8_t{0};

  TapeBlock first;
  first.type = TapeBlockType::PureData;
  first.add_info(TapeInfo::Title, "Header: " + program.name);
  FskWriter first_signal(first, kZero, kOne, kStopBits);
  first_signal.ones(kHeaderLeader);
  write_block(first_signal, header);
  first.data.assign(header.begin(), header.end());

  TapeBlock second;
  second.type = TapeBlockType::PureData;
  second.add_info(TapeInfo::Title, (program.machine_code ? "Machine code, " : "BASIC, ") +
                                       std::to_string(program.data.size()) + " bytes");
  FskWriter second_signal(second, kZero, kOne, kStopBits);
  second_signal.ones(kDataLeader);
  write_block(second_signal, program.data);
  second_signal.ones(kDataTrailer);
  second.data = program.data;

  std::vector<TapeBlock> blocks;
  blocks.push_back(std::move(first));
  blocks.push_back(std::move(second));
  return blocks;
}

} // namespace vitrine::devices
