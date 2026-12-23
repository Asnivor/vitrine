// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/z1013/headersave.h"

#include <algorithm>
#include <cstddef>

namespace vitrine::cores::z1013 {
namespace {

constexpr std::size_t kBlockSize = 32;
constexpr std::uint16_t kHeaderAddress = 0x00E0; // where the monitors keep the header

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

} // namespace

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
