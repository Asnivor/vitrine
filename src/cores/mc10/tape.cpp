// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Nathan Woods
// Derived from: MAME @ db241df3f0
//               src/lib/formats/coco_cas.cpp, coco_cas.h (the CoCo CAS block finder and modulated waveform)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.

#include "cores/mc10/tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <array>
#include <cstdio>
#include <string>

namespace vitrine::cores::mc10 {

namespace {

using devices::TapeBlock;
using devices::TapeBlockType;
using devices::TapeInfo;

// The MC-10's tones: a 0 bit one cycle of 1200 Hz, a 1 bit one cycle of 2400 Hz (the ROM's CSAVE loops: 64
// against 32 iterations), in 3.5 MHz tape T-states.
constexpr double kZeroHalfTstates = 3'500'000.0 / (2.0 * 1200.0);
constexpr double kOneHalfTstates = 3'500'000.0 / (2.0 * 2400.0);
constexpr int kLeaderBytes = 128;
constexpr double kSilenceSeconds = 1.0;

struct CasBlock {
  std::uint8_t type = 0;
  std::vector<std::uint8_t> bytes;  // type, length, data, checksum (as MAME's block buffer)
  bool checksum_ok = false;
  int synccount = 0;
};

// MAME's get_cas_block: scan the bytes bit by bit for the sync byte &3C, then the file type, length and data
// bytes aligned to that bit position, and its checksum.
bool get_cas_block(std::span<const std::uint8_t> image, std::size_t& offset, CasBlock& out) {
  int state = 0;
  int phase = 0;
  unsigned p = 0;
  std::uint8_t block_length = 0;
  std::uint8_t block_checksum = 0;
  out = {};
  for (std::size_t current = offset; current < image.size();) {
    p |= static_cast<unsigned>(image[current]) << 8;
    ++current;
    for (int i = 0; i < 8; ++i) {
      p >>= 1;
      if (state == 0) {
        if ((p & 0xFFu) == 0x3Cu) {
          phase = i;
          ++state;
        } else if ((p & 0xFFu) == 0x55u) {
          ++out.synccount;
        }
      } else if (i == phase) {
        const auto b = static_cast<std::uint8_t>(p & 0xFFu);
        out.bytes.push_back(b);
        switch (state) {
        case 1:
          out.type = b;
          block_checksum = b;
          ++state;
          break;
        case 2:
          block_length = b;
          block_checksum = static_cast<std::uint8_t>(block_checksum + b);
          ++state;
          break;
        case 3:
          if (block_length != 0) {
            --block_length;
            block_checksum = static_cast<std::uint8_t>(block_checksum + b);
          } else {
            offset = current;
            out.checksum_ok = b == block_checksum;
            return out.checksum_ok;
          }
          break;
        default:
          break;
        }
      }
    }
  }
  return false;
}

// A block writer: periods are half-cycles in 3.5 MHz T-states with carried fractions (no drift).
class Signal {
public:
  explicit Signal(TapeBlock& block) : block_(block) {}

  void silence(double seconds) {
    const double t = seconds * 3'500'000.0 + carry_;
    const auto p = static_cast<int>(t);
    carry_ = t - p;
    if (p > 0) {
      block_.add_period(p, false);
    }
  }

  void byte(std::uint8_t value) {
    for (int bit = 0; bit < 8; ++bit) {
      const double half = ((value >> bit) & 1) != 0 ? kOneHalfTstates : kZeroHalfTstates;
      for (int h = 0; h < 2; ++h) {
        const double t = half + carry_;
        const int p = static_cast<int>(t);
        carry_ = t - p;
        block_.add_period(p, h == 1);
      }
    }
  }

  void filler(std::uint8_t value, int count) {
    for (int i = 0; i < count; ++i) {
      byte(value);
    }
  }

  void data(std::span<const std::uint8_t> bytes) {
    for (const auto b : bytes) {
      byte(b);
    }
  }

private:
  TapeBlock& block_;
  double carry_ = 0.0;
};

} // namespace

bool is_mc10_cas(std::span<const std::uint8_t> data) {
  std::size_t i = 0;
  while (i < data.size() && i < 4096 && data[i] == 0x55) {
    ++i;
  }
  return i >= 2 && i < data.size() && data[i] == 0x3C;
}

std::vector<TapeBlock> read_mc10_cas(std::span<const std::uint8_t> data) {
  if (data.empty()) {
    throw devices::TapeFormatError("The CAS file is empty");
  }
  std::vector<TapeBlock> blocks;
  std::size_t offset = 0;
  int last_type = 0;
  std::string program;
  std::size_t raw_from = data.size();
  for (;;) {
    const std::size_t block_start = offset;
    CasBlock cb;
    if (!get_cas_block(data, offset, cb)) {
      raw_from = block_start;
      break;
    }
    TapeBlock b;
    b.type = TapeBlockType::CasData;
    b.initial_level = false;
    Signal signal(b);
    if (last_type == 0 || last_type == 0xFF || cb.type == 0) {
      signal.silence(kSilenceSeconds);
      signal.filler(0x55, kLeaderBytes);
    } else if (cb.synccount != 0) {
      signal.filler(0x55, cb.synccount);
    }
    static constexpr std::array<std::uint8_t, 2> kMagic = {0x55, 0x3C};
    signal.data(kMagic);
    signal.data(cb.bytes);
    signal.byte(0x55);
    if (cb.type == 0 && cb.bytes.size() >= 18) {
      // name file: type, length, 15-byte payload (name, kind, ...), checksum
      const auto* p = cb.bytes.data() + 2;
      program.clear();
      for (int i = 0; i < 8; ++i) {
        const char c = static_cast<char>(p[i]);
        program.push_back(c >= 32 && c < 127 ? c : ' ');
      }
      while (!program.empty() && program.back() == ' ') {
        program.pop_back();
      }
      static constexpr const char* kKinds[] = {"BASIC", "Data", "Machine code"};
      const int kind = p[8];
      b.add_info(TapeInfo::Program, program);
      b.add_info(TapeInfo::Type, kind <= 2 ? kKinds[kind] : "Unknown");
      char buf[64];
      std::snprintf(buf, sizeof buf, "&%04X", (static_cast<unsigned>(p[13]) << 8) | p[14]);
      b.add_info(TapeInfo::Comments, std::string("Load ") + buf);
    } else if (cb.type == 1) {
      char buf[32];
      std::snprintf(buf, sizeof buf, "%zu", cb.bytes.size() - 3);
      b.add_info(TapeInfo::DataLength, buf);
    } else if (cb.type == 0xFF) {
      b.add_info(TapeInfo::Comments, "End of file");
    }
    b.add_info(TapeInfo::CustomInfo, cb.checksum_ok ? "Checksum OK" : "Checksum bad");
    blocks.push_back(std::move(b));
    last_type = cb.type;
  }
  if (raw_from < data.size()) {
    // the remaining bytes, as MAME's read_modulated_data does: raw bytes as bits
    TapeBlock b;
    b.type = TapeBlockType::CasData;
    b.initial_level = false;
    Signal signal(b);
    signal.data(data.subspan(raw_from));
    b.add_info(TapeInfo::Comments, "Raw data");
    blocks.push_back(std::move(b));
  }
  if (blocks.empty()) {
    throw devices::TapeFormatError("The CAS file holds no blocks");
  }
  TapeBlock gap;
  gap.type = TapeBlockType::Pause;
  gap.add_period(350'000, false);  // 0.1 s
  blocks.push_back(std::move(gap));
  return blocks;
}

} // namespace vitrine::cores::mc10
