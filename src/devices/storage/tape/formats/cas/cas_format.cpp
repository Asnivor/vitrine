// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Dragon's and the Tandy Color Computer's .CAS: the bytes as the BASIC ROM writes them to tape, each bit one
// cycle of a tone, least significant first: a 0 a cycle of about 1200 Hz, a 1 of about 2400 Hz. The cycle widths
// are XRoar's (tape_cas.c: 813 and 435 samples of 16 at its 14.31818 MHz tick, as measured off real tapes: 1102 Hz
// and 2052 Hz), its signal low for the first half of each cycle and high for the second.
//
// The tape is cut into blocks where the ROM's own blocks are (a leader of &55, the sync &3C, the type, the
// length, the data, the checksum, a trailing &55), each named from its namefile block.

#include "devices/storage/tape/formats/tape_formats.h"

#include <cstdio>
#include <string>

namespace vitrine::devices {

namespace {

// a half-cycle of each bit, in 3.5 MHz T-states
constexpr double kTickTstates = 3'500'000.0 / 14'318'180.0;
constexpr double kHalf0 = 6496.0 * kTickTstates;  // 1102 Hz
constexpr double kHalf1 = 3488.0 * kTickTstates;  // 2052 Hz

struct CasBlock {
  std::size_t start = 0, end = 0;
  int type = -1;  // the ROM block's type (0 name, 1 data, &FF end of file); -1 not a ROM block
  std::vector<std::uint8_t> payload;
  bool checksum_ok = false;
};

// The ROM's blocks found in the bytes; anything between them goes with the block it precedes.
std::vector<CasBlock> find_blocks(std::span<const std::uint8_t> d) {
  std::vector<CasBlock> out;
  std::size_t i = 0;
  std::size_t pending = 0;  // where the current block's bytes began
  while (i < d.size()) {
    // a leader, then the sync byte
    std::size_t j = i;
    while (j < d.size() && d[j] == 0x55) ++j;
    // (a block straight after another needs no leader: CAS files often drop it, an end-of-file block's too)
    if ((j > i || i == pending) && j + 2 < d.size() && d[j] == 0x3C) {
      const int type = d[j + 1];
      const std::size_t len = d[j + 2];
      const std::size_t body = j + 3;
      if (body + len < d.size()) {
        CasBlock b;
        b.start = pending;
        b.type = type;
        b.payload.assign(d.begin() + static_cast<std::ptrdiff_t>(body), d.begin() + static_cast<std::ptrdiff_t>(body + len));
        unsigned sum = static_cast<unsigned>(type) + static_cast<unsigned>(len);
        for (auto v : b.payload) sum += v;
        b.checksum_ok = (sum & 0xFF) == d[body + len];
        std::size_t end = body + len + 1;
        if (end < d.size() && d[end] == 0x55) ++end;  // the trailer byte
        b.end = end;
        out.push_back(std::move(b));
        i = pending = end;
        continue;
      }
    }
    i = j > i ? j : i + 1;
  }
  if (pending < d.size()) {
    CasBlock rest;
    rest.start = pending;
    rest.end = d.size();
    out.push_back(std::move(rest));
  }
  return out;
}

std::string block_name(const std::vector<std::uint8_t>& p) {
  std::string name;
  for (std::size_t k = 0; k < 8 && k < p.size(); ++k) {
    const char c = static_cast<char>(p[k]);
    name.push_back(c >= 32 && c < 127 ? c : ' ');
  }
  while (!name.empty() && name.back() == ' ') name.pop_back();
  return name;
}

} // namespace

bool is_cas(std::span<const std::uint8_t> d) {
  // a leader of &55 then the sync byte &3C near the start (the ROM writes 128 leader bytes)
  std::size_t i = 0;
  while (i < d.size() && i < 4096 && d[i] == 0x55) ++i;
  return i >= 2 && i < d.size() && d[i] == 0x3C;
}

std::vector<TapeBlock> read_cas(std::span<const std::uint8_t> d) {
  if (d.empty()) {
    throw TapeFormatError("The CAS file is empty");
  }
  std::vector<TapeBlock> blocks;
  double carry = 0.0;  // the fraction of a T-state carried between periods (no drift)
  std::string program;
  int previous_type = -1;
  for (const auto& cb : find_blocks(d)) {
    // A real tape has a long leader where the ROM started the motor (CSAVE's motor delay, then 128 bytes of &55);
    // CAS files often keep only a few bytes of it, and the loading ROM's own motor delay (about half a second)
    // would pass a short leader by before its sync needs 96 leader bits. Before a namefile block, the block after
    // it, and the first block after an end-of-file block (a loader's next file), the leader is made up to 256
    // bytes: the delay's worth and the ROM's 128. (XRoar instead skips the delay when it sees a short leader.) No
    // silence is added: a ROM that keeps the motor running between blocks reads leader where a gap would have
    // been, as a real tape has it.
    const bool starts_run = cb.type == 0 || previous_type == 0 || (previous_type == 0xFF && cb.type >= 0);
    previous_type = cb.type;
    TapeBlock b;
    b.type = TapeBlockType::CasData;
    b.initial_level = false;
    b.data.assign(d.begin() + static_cast<std::ptrdiff_t>(cb.start), d.begin() + static_cast<std::ptrdiff_t>(cb.end));
    std::size_t leader = 0;
    while (cb.start + leader < cb.end && d[cb.start + leader] == 0x55) ++leader;
    const std::size_t pad = starts_run && leader < 256 ? 256 - leader : 0;
    for (std::size_t k = 0; k < pad + (cb.end - cb.start); ++k) {
      const std::uint8_t byte = k < pad ? 0x55 : d[cb.start + (k - pad)];
      for (int bit = 0; bit < 8; ++bit) {
        const double half = ((byte >> bit) & 1) != 0 ? kHalf1 : kHalf0;
        for (int h = 0; h < 2; ++h) {
          const double t = half + carry;
          const int p = static_cast<int>(t);
          carry = t - p;
          b.add_period(p, h == 1);
        }
      }
    }
    char buf[64];
    if (cb.type == 0 && cb.payload.size() >= 15) {
      program = block_name(cb.payload);
      static const char* kKinds[] = {"BASIC", "Data", "Machine code"};
      const int kind = cb.payload[8];
      b.add_info(TapeInfo::Program, program);
      b.add_info(TapeInfo::Type, kind <= 2 ? kKinds[kind] : "Unknown");
      std::snprintf(buf, sizeof buf, "&%04X", (cb.payload[13] << 8) | cb.payload[14]);
      b.add_info(TapeInfo::Comments, std::string("Load ") + buf);
    } else if (cb.type == 1) {
      std::snprintf(buf, sizeof buf, "%zu", cb.payload.size());
      b.add_info(TapeInfo::DataLength, buf);
    } else if (cb.type == 0xFF) {
      b.add_info(TapeInfo::Comments, "End of file");
    }
    if (cb.type >= 0) {
      b.add_info(TapeInfo::CustomInfo, cb.checksum_ok ? "Checksum OK" : "Checksum bad");
    }
    blocks.push_back(std::move(b));
  }
  // an ending gap, so the last bits are heard out
  TapeBlock gap;
  gap.type = TapeBlockType::Pause;
  gap.add_period(350'000, false);  // 0.1 s
  blocks.push_back(std::move(gap));
  return blocks;
}

} // namespace vitrine::devices
