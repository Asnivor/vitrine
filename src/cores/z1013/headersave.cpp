// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/z1013/headersave.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <cstddef>

namespace vitrine::cores::z1013 {
namespace {

constexpr std::size_t kHeaderSize = 32;
constexpr std::size_t kBlockSize = 32;
constexpr std::uint8_t kHeaderMark = 0xD3;
constexpr std::uint16_t kHeaderAddress = 0x00E0; // where the monitors keep the header

constexpr std::string_view kKcTapSignature = "\xC3KC-TAPE by AF. ";
constexpr std::size_t kKcRecordSize = 129; // a record number and 128 bytes

// The monitor's SAVE (&F383-&F3F7), in T-states of the CPU between two changes of its output.
constexpr int kLeaderHalfWave = 1540;
constexpr int kSeparatorHalfWave = 780;
constexpr int kLongHalfWave = 759;  // a 1
constexpr int kShortHalfWave = 380; // a 0 is two of these
constexpr int kFirstLeader = 2000;  // half waves before the first block (the monitor's &0033)
constexpr int kBlockLeader = 14;    // and before the others
constexpr double kTapeMhz = 3.5;

std::uint16_t word(std::span<const std::uint8_t> bytes, std::size_t offset) {
  return static_cast<std::uint16_t>(bytes[offset] | (bytes[offset + 1] << 8));
}

std::string printable(std::span<const std::uint8_t> bytes) {
  std::string text;
  for (const std::uint8_t byte : bytes) {
    text += byte >= 0x20 && byte < 0x7F ? static_cast<char>(byte) : ' ';
  }
  while (!text.empty() && text.back() == ' ') {
    text.pop_back();
  }
  return text;
}

// Writes the monitor's half waves into a tape block.
class SignalWriter {
public:
  SignalWriter(devices::TapeBlock& block, bool& level, int cpu_mhz)
      : block_(block), level_(level), scale_(kTapeMhz / cpu_mhz) {}

  void half_waves(int count, int cycles) {
    for (int index = 0; index < count; ++index) {
      level_ = !level_;
      block_.add_period(static_cast<int>(cycles * scale_ + 0.5), level_);
    }
  }

  void write_word(std::uint16_t value) {
    for (int bit = 0; bit < 16; ++bit) {
      if (((value >> bit) & 1) != 0) {
        half_waves(1, kLongHalfWave);
      } else {
        half_waves(2, kShortHalfWave);
      }
    }
  }

  // 32 bytes with their address (or the program's, as Headersave writes it) in front and their sum behind.
  void write_block(int leader, std::uint16_t address, std::span<const std::uint8_t> bytes) {
    half_waves(leader, kLeaderHalfWave);
    half_waves(2, kSeparatorHalfWave);
    write_word(address);
    std::uint16_t sum = address;
    for (std::size_t offset = 0; offset < kBlockSize; offset += 2) {
      const std::uint16_t value = word(bytes, offset);
      sum = static_cast<std::uint16_t>(sum + value);
      write_word(value);
    }
    write_word(sum);
  }

private:
  devices::TapeBlock& block_;
  bool& level_;
  double scale_;
};

Program read_kc_tap(std::span<const std::uint8_t> image) {
  std::vector<std::uint8_t> bytes;
  for (std::size_t offset = kKcTapSignature.size(); offset + kKcRecordSize <= image.size(); offset += kKcRecordSize) {
    const auto record = image.subspan(offset + 1, kKcRecordSize - 1);
    bytes.insert(bytes.end(), record.begin(), record.end());
  }
  constexpr std::size_t kKcHeader = 128;
  if (bytes.size() <= kKcHeader) {
    throw devices::TapeFormatError("The tape holds no program");
  }
  // the KC's file control block: the name, then at 16 the number of addresses and the addresses
  Program program;
  program.name = printable(std::span(bytes).first(8));
  program.load = word(bytes, 17);
  program.end = static_cast<std::uint16_t>(word(bytes, 19) - 1); // the KC gives the address after the last
  program.start = bytes[16] >= 3 ? word(bytes, 21) : program.load;
  program.type = 'C';
  bytes.erase(bytes.begin(), bytes.begin() + kKcHeader);
  if (program.end < program.load) {
    throw devices::TapeFormatError("The tape's program has no length");
  }
  bytes.resize(static_cast<std::size_t>(program.end - program.load) + 1, 0);
  program.data = std::move(bytes);

  program.header.assign(kHeaderSize, 0x20);
  const auto put = [&](std::size_t offset, std::uint16_t value) {
    program.header[offset] = static_cast<std::uint8_t>(value & 0xFF);
    program.header[offset + 1] = static_cast<std::uint8_t>(value >> 8);
  };
  put(0, program.load);
  put(2, program.end);
  put(4, program.start);
  program.header[12] = static_cast<std::uint8_t>(program.type);
  std::fill_n(program.header.begin() + 13, 3, kHeaderMark);
  std::copy(program.name.begin(), program.name.end(), program.header.begin() + 16);
  return program;
}

} // namespace

bool is_headersave(std::span<const std::uint8_t> image) {
  return image.size() > kHeaderSize && image[13] == kHeaderMark && image[14] == kHeaderMark &&
         image[15] == kHeaderMark && word(image, 2) >= word(image, 0);
}

bool is_kc_tap(std::span<const std::uint8_t> image) {
  return image.size() > kKcTapSignature.size() &&
         std::equal(kKcTapSignature.begin(), kKcTapSignature.end(), image.begin(),
                    [](char expected, std::uint8_t byte) { return static_cast<std::uint8_t>(expected) == byte; });
}

Program read_program(std::span<const std::uint8_t> image, std::string_view name) {
  if (is_kc_tap(image)) {
    return read_kc_tap(image);
  }
  // Text files made by other programs leave the three marks out, but keep the addresses.
  if (image.size() <= kHeaderSize || word(image, 2) < word(image, 0)) {
    throw devices::TapeFormatError(std::string(name) + " is not a Z 1013 program: it has no Headersave header");
  }
  Program program;
  program.load = word(image, 0);
  program.end = word(image, 2);
  program.start = word(image, 4);
  program.type = image[12] >= 0x20 && image[12] < 0x7F ? static_cast<char>(image[12]) : ' ';
  program.name = printable(image.subspan(16, 16));
  program.header.assign(image.begin(), image.begin() + kHeaderSize);
  const std::size_t length = static_cast<std::size_t>(program.end - program.load) + 1;
  const auto body = image.subspan(kHeaderSize);
  program.data.assign(body.begin(), body.begin() + static_cast<std::ptrdiff_t>(std::min(length, body.size())));
  return program;
}

std::vector<devices::TapeBlock> tape_blocks(const Program& program, int cpu_mhz) {
  std::vector<devices::TapeBlock> blocks(2);
  bool level = false;

  devices::TapeBlock& header = blocks[0];
  header.type = devices::TapeBlockType::PureData;
  header.initial_level = level;
  header.data = program.header;
  header.add_info(devices::TapeInfo::Title, "Header: " + program.name);
  SignalWriter(header, level, cpu_mhz).write_block(kFirstLeader, kHeaderAddress, program.header);

  devices::TapeBlock& body = blocks[1];
  body.type = devices::TapeBlockType::PureData;
  body.initial_level = level;
  body.data = program.data;
  body.add_info(devices::TapeInfo::Title,
                std::string("Program: ") + program.name + ", " + std::to_string(program.data.size()) + " bytes");
  SignalWriter writer(body, level, cpu_mhz);
  std::vector<std::uint8_t> padded = program.data;
  padded.resize((padded.size() + kBlockSize - 1) / kBlockSize * kBlockSize, 0);
  for (std::size_t offset = 0; offset < padded.size(); offset += kBlockSize) {
    writer.write_block(offset == 0 ? kFirstLeader : kBlockLeader, static_cast<std::uint16_t>(program.load + offset),
                       std::span(padded).subspan(offset, kBlockSize));
  }
  // The loader waits for the change after the last bit: the tape runs out with a few half waves more.
  writer.half_waves(kBlockLeader, kLeaderHalfWave);
  return blocks;
}

} // namespace vitrine::cores::z1013
