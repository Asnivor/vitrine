// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Wilbert Pol
// Derived from: MAME @ db241df3f0
//               src/lib/formats/ace_tap.cpp (the .tap frame and its waveform: the pilot, sync, bit and end
//               mark sample counts), and src/mame/cantab/jupace.cpp's snapshot notes
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
//
// The Jupiter Ace's cassette format: each block starts with a two-byte length, then that many bytes. The signal
// MAME's filler makes from it is, at 44.1 kHz,
//
//   2 s silence; pilot (4096 cycles of 27 samples high, 27 low, for a 26-byte header, else 512);
//   sync (8 high, 11 low); the block's type byte (00 for a header, FF for data);
//   the payload, each bit a cycle (10 high, 11 low for a 0, 21 and 22 for a 1), most significant first;
//   the end mark (12 high, 57 low); 3 s silence.
//
// The ROM reads a bit by timing one whole cycle (see the acceleration note in jupace.cpp), so the periods here
// are in the tape framework's 3.5 MHz T-states.

#include "cores/jupace/jupace_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

namespace vitrine::cores::jupace {

namespace {

using devices::TapeBlock;
using devices::TapeBlockType;
using devices::TapeInfo;

constexpr int kSampleRate = 44100;
constexpr int kTapeHz = 3500000;

// One sample at 44.1 kHz in tape T-states.
constexpr int tstates(int samples) {
  return (samples * kTapeHz + kSampleRate / 2) / kSampleRate;
}

constexpr int kPilotHeaderCycles = 4096;
constexpr int kPilotDataCycles = 512;
constexpr std::size_t kHeaderSize = 0x001A;

void pulse(TapeBlock& block, int high_samples, int low_samples) {
  block.add_period(tstates(high_samples), true);
  block.add_period(tstates(low_samples), false);
}

void silence(TapeBlock& block, int seconds) {
  block.add_period(seconds * kTapeHz, false);
}

void byte(TapeBlock& block, std::uint8_t value) {
  for (int bit = 7; bit >= 0; --bit) {
    if ((value & (1U << bit)) != 0) {
      pulse(block, 21, 22);
    } else {
      pulse(block, 10, 11);
    }
  }
}

// The header's name: ten bytes, padded with spaces (and the high bit set on the last one by some programs).
std::string header_name(std::span<const std::uint8_t> payload) {
  std::string name;
  if (payload.size() < 11) {
    return name;
  }
  for (std::size_t i = 1; i < 11; ++i) {
    auto c = static_cast<char>(payload[i] & 0x7F);
    if (c != ' ' && (c < 0x20 || c == 0x7F)) {
      return {};
    }
    name.push_back(c);
  }
  while (!name.empty() && name.back() == ' ') {
    name.pop_back();
  }
  return name;
}

} // namespace

bool is_ace_tap(std::span<const std::uint8_t> data) {
  return data.size() >= 0x1C && data[0] == 0x1A && data[1] == 0x00;
}

std::vector<TapeBlock> read_ace_tap(std::span<const std::uint8_t> data) {
  if (!is_ace_tap(data)) {
    throw devices::TapeFormatError("Not a Jupiter Ace .tap (it must begin with 1A 00)");
  }
  std::vector<TapeBlock> blocks;
  std::size_t pos = 0;
  while (pos < data.size()) {
    if (pos + 2 > data.size()) {
      throw devices::TapeFormatError("The .tap ends in the middle of a block's length");
    }
    const auto length = static_cast<std::size_t>(data[pos] | (data[pos + 1] << 8));
    pos += 2;
    if (pos + length > data.size()) {
      throw devices::TapeFormatError("The .tap ends in the middle of a block");
    }
    const auto payload = data.subspan(pos, length);
    pos += length;

    TapeBlock block;
    block.type = TapeBlockType::StandardSpeedData;
    block.data.assign(payload.begin(), payload.end());
    block.initial_level = true;
    // the leading silence, the pilot, the sync and the block-type byte: a header is marked 00, data FF
    silence(block, 2);
    const bool header = length == kHeaderSize;
    for (int i = 0; i < (header ? kPilotHeaderCycles : kPilotDataCycles); ++i) {
      pulse(block, 27, 27);
    }
    pulse(block, 8, 11);
    byte(block, header ? 0x00 : 0xFF);
    for (const std::uint8_t value : payload) {
      byte(block, value);
    }
    pulse(block, 12, 57);
    silence(block, 3);

    block.set_block_id(static_cast<int>(TapeBlockType::StandardSpeedData));
    block.add_info(TapeInfo::DataLength, std::to_string(length));
    block.add_info(TapeInfo::PilotPulseCount, std::to_string(header ? kPilotHeaderCycles : kPilotDataCycles));
    block.add_info(TapeInfo::ZeroBitLength, std::to_string(tstates(21)));
    block.add_info(TapeInfo::OneBitLength, std::to_string(tstates(43)));
    if (header) {
      // a file header: type, name, length and load address
      block.add_info(TapeInfo::Type, payload.empty() || payload[0] == 0 ? "Dict" : "Bytes");
      const auto name = header_name(payload);
      if (!name.empty()) {
        block.add_info(TapeInfo::Program, name);
      }
      if (length >= 15) {
        block.add_info(TapeInfo::DataBytes, std::to_string(payload[11] | (payload[12] << 8)));
      }
      if (length >= 17) {
        const auto address = static_cast<std::uint16_t>(payload[13] | (payload[14] << 8));
        block.add_info(TapeInfo::CustomInfo, "Load " + std::to_string(address));
      }
    } else {
      block.add_info(TapeInfo::Type, "Data");
    }
    blocks.push_back(std::move(block));
  }
  return blocks;
}

} // namespace vitrine::cores::jupace
