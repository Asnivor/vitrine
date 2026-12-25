// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Written from the Model 100's ROM (&6F46 to &7042, which write and read a bit, and &2610 and &2667, the header), and
// the PC-8201's.

#include "devices/storage/tape/formats/m100_co/m100_co_format.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <array>
#include <cctype>
#include <string>

namespace vitrine::devices {
namespace {

// In 3.5 MHz T-states: a 1 is a cycle of 2400 Hz and a 0 one of 1200 Hz.
constexpr int kOneHalf = 3'500'000 / 4800;
constexpr int kZeroHalf = 3'500'000 / 2400;
constexpr int kGap = 3'500'000 / 2; // the motor gets up to speed before each block

// The PC-8201's: a 0 is two cycles of 1200 Hz and a 1 four of 2400 Hz, after a pilot of each tone.
constexpr int kNecZeroCycles = 2;
constexpr int kNecOneCycles = 4;
constexpr int kNecZeroPilot = 3000; // bits
constexpr int kNecOnePilot = 600;
constexpr int kNecStopBits = 2;

constexpr int kLeaderBytes = 512;
constexpr std::uint8_t kLeader = 0x55;
constexpr std::uint8_t kSync = 0x7F;
constexpr std::uint8_t kMachineCode = 0xD0;
constexpr std::uint8_t kDataBlock = 0x8D;
constexpr int kTrailingBytes = 20;
constexpr std::size_t kNameLength = 6;
constexpr std::size_t kHeaderSize = 6;

class Signal {
public:
  Signal(TapeBlock& block, M100Tape tape) : block_(block), nec_(tape == M100Tape::Nec) {
    block_.type = TapeBlockType::CasData;
    block_.add_period(kGap, false);
    if (nec_) {
      for (int index = 0; index < kNecZeroPilot; ++index) {
        bit(false);
      }
      for (int index = 0; index < kNecOnePilot; ++index) {
        bit(true);
      }
      return;
    }
    for (int index = 0; index < kLeaderBytes; ++index) {
      bits(kLeader);
    }
    bits(kSync);
  }

  void byte(std::uint8_t value) {
    bit(false); // a start bit
    if (nec_) {
      for (int mask = 1; mask <= 0x80; mask <<= 1) {
        bit((value & mask) != 0);
      }
      for (int index = 0; index < kNecStopBits; ++index) {
        bit(true);
      }
      return;
    }
    bits(value);
  }
  void end(std::uint8_t sum) {
    byte(static_cast<std::uint8_t>(-sum & 0xFF));
    for (int index = 0; index < kTrailingBytes; ++index) {
      byte(0);
    }
  }

private:
  void bit(bool one) {
    const int half = one ? kOneHalf : kZeroHalf;
    const int cycles = nec_ ? (one ? kNecOneCycles : kNecZeroCycles) : 1;
    for (int cycle = 0; cycle < cycles; ++cycle) {
      block_.add_period(half, false);
      block_.add_period(half, true);
    }
  }
  void bits(std::uint8_t value) {
    for (int mask = 0x80; mask != 0; mask >>= 1) {
      bit((value & mask) != 0);
    }
  }

  TapeBlock& block_;
  bool nec_;
};

// The six characters the machine keeps of a name, without the folders or the extension.
std::array<std::uint8_t, kNameLength> tape_name(std::string_view name) {
  const std::size_t slash = name.find_last_of("/\\");
  if (slash != std::string_view::npos) {
    name.remove_prefix(slash + 1);
  }
  name = name.substr(0, name.rfind('.'));
  std::array<std::uint8_t, kNameLength> out{};
  out.fill(' ');
  std::size_t length = 0;
  for (const char c : name) {
    const auto letter = static_cast<unsigned char>(c);
    if (length < out.size() && letter < 0x80 && std::isalnum(letter) != 0) {
      out[length++] = static_cast<std::uint8_t>(std::toupper(letter));
    }
  }
  return out;
}

} // namespace

std::optional<M100Program> read_m100_program(std::span<const std::uint8_t> file) {
  if (file.size() <= kHeaderSize) {
    return std::nullopt;
  }
  const auto word = [&](std::size_t at) { return static_cast<std::uint16_t>(file[at] | (file[at + 1] << 8)); };
  const std::size_t length = word(2);
  if (length == 0 || kHeaderSize + length > file.size() || word(0) + length > 0x10000) {
    return std::nullopt;
  }
  return M100Program{word(0), word(4), file.subspan(kHeaderSize, length)};
}

std::vector<TapeBlock> read_m100_co(std::span<const std::uint8_t> file, std::string_view name, M100Tape tape) {
  const auto program = read_m100_program(file);
  if (!program) {
    throw TapeFormatError("This isn't a Model 100 machine-code file: its length doesn't match its header");
  }
  const auto title = tape_name(name);

  std::vector<TapeBlock> blocks(2);
  TapeBlock& header = blocks[0];
  header.add_info(TapeInfo::Program, std::string(title.begin(), title.end()));
  Signal header_signal(header, tape);
  header_signal.byte(kMachineCode);
  std::uint8_t sum = 0;
  const auto put = [&](std::uint8_t value) {
    header_signal.byte(value);
    sum = static_cast<std::uint8_t>(sum + value);
  };
  for (const std::uint8_t letter : title) {
    put(letter);
  }
  const auto length = static_cast<std::uint16_t>(program->bytes.size());
  for (const std::uint16_t word : {program->load, length, program->start, std::uint16_t{0}, std::uint16_t{0}}) {
    put(static_cast<std::uint8_t>(word & 0xFF));
    put(static_cast<std::uint8_t>(word >> 8));
  }
  header_signal.end(sum);

  TapeBlock& data = blocks[1];
  data.data.assign(program->bytes.begin(), program->bytes.end());
  data.add_info(TapeInfo::DataBytes, std::to_string(program->bytes.size()) + " bytes");
  Signal data_signal(data, tape);
  data_signal.byte(kDataBlock);
  sum = 0;
  for (const std::uint8_t value : program->bytes) {
    data_signal.byte(value);
    sum = static_cast<std::uint8_t>(sum + value);
  }
  data_signal.end(sum);
  data.add_period(kGap, false);
  return blocks;
}

} // namespace vitrine::devices
