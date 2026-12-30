// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Sean Young
// Derived from: MAME @ db241df3f0
//               src/lib/formats/svi_cas.cpp (the SVI cassette's signal: the header, the bit periods, the block
// markers and the sample counts).
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
//
// Re-implemented as a Vitrine tape format: MAME builds a 44.1 kHz waveform for its cassette device; here the same
// sample runs become pulse periods in 3.5 MHz T-states, the format layer's unit, so the shared deck plays them.

#include "devices/storage/tape/formats/tape_formats.h"

#include <array>
#include <cstring>
#include <string>

namespace vitrine::devices {

namespace {

// The 17 bytes that stand before each block: sixteen &55 and a &7F.
constexpr std::array<std::uint8_t, 17> kBlockMarker = {
    0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x7F};

// MAME's sample counts at 44.1 kHz: a "0" pulse is high then low, a "1" pulse high then low.
constexpr int kZeroHigh = 18, kZeroHighLong = 21, kZeroLow = 19;
constexpr int kOneHigh = 9, kOneLow = 9;
constexpr int kHeaderPeriods = 1600;
constexpr int kBlockGapSamples = 24220; // the end-of-block marker (high)
constexpr int kLeadSamples = 200;       // silence before the first block

// One sample at 44.1 kHz in 3.5 MHz T-states: 79.365 ... The fraction is carried so a long run keeps its rate.
constexpr double kTstatesPerSample = 3'500'000.0 / 44'100.0;

bool marker_at(std::span<const std::uint8_t> d, std::size_t at) {
  return at + kBlockMarker.size() <= d.size() &&
         std::memcmp(d.data() + at, kBlockMarker.data(), kBlockMarker.size()) == 0;
}

// Ten equal &D3 (BASIC) or &D0 (binary) then a six-character name: the SVI's file header block.
std::string header_name(std::span<const std::uint8_t> payload) {
  if (payload.size() < 16) {
    return {};
  }
  for (std::size_t i = 1; i < 10; ++i) {
    if (payload[i] != payload[0] || (payload[0] != 0xD3 && payload[0] != 0xD0)) {
      return {};
    }
  }
  std::string name(payload.begin() + 10, payload.begin() + 16);
  while (!name.empty() && (name.back() == ' ' || name.back() == 0 || name.back() == static_cast<char>(0xFF))) {
    name.pop_back();
  }
  return name;
}

// A pulse train: a run of high samples or low samples, in tape T-states.
struct Emitter {
  TapeBlock& block;
  double carry = 0.0;
  bool level = false; // the line's level at the end of the last period

  void samples(int count, bool high) {
    if (count <= 0) {
      return;
    }
    if (high == level) {
      return; // (two runs at one level are one period)
    }
    carry += static_cast<double>(count) * kTstatesPerSample;
    const auto whole = static_cast<int>(carry);
    carry -= whole;
    block.add_period(whole, high);
    level = high;
  }
  void zero(bool long_pulse = false) {
    samples(long_pulse ? kZeroHighLong : kZeroHigh, true);
    samples(kZeroLow, false);
  }
  void one() {
    samples(kOneHigh, true);
    samples(kOneLow, false);
  }
  void byte(std::uint8_t value) {
    zero(true); // the start bit
    for (int bit = 7; bit >= 0; --bit) {
      if ((value & (1u << bit)) != 0) {
        one();
      } else {
        zero();
      }
    }
  }
};

} // namespace

bool is_svi_cas(std::span<const std::uint8_t> data) { return marker_at(data, 0); }

std::vector<TapeBlock> read_svi_cas(std::span<const std::uint8_t> data) {
  if (!is_svi_cas(data)) {
    throw TapeFormatError("Not an SVI CAS file: it doesn't start with the &55 block marker");
  }
  std::vector<std::size_t> markers;
  for (std::size_t i = 0; i + kBlockMarker.size() <= data.size(); ++i) {
    if (marker_at(data, i)) {
      markers.push_back(i);
      i += kBlockMarker.size() - 1;
    }
  }
  std::vector<TapeBlock> out;
  std::string file_name;
  for (std::size_t m = 0; m < markers.size(); ++m) {
    const auto begin = markers[m] + kBlockMarker.size();
    const auto end = m + 1 < markers.size() ? markers[m + 1] : data.size();
    const auto payload = data.subspan(begin, end - begin);
    if (payload.empty()) {
      continue;
    }
    TapeBlock block;
    block.type = TapeBlockType::SviCasData;
    block.data.assign(payload.begin(), payload.end());
    block.initial_level = false;
    Emitter emitter{block};
    if (out.empty()) {
      emitter.samples(kLeadSamples, false); // (silence: the line low)
    }
    // the block's header: 1600 "0" then "1" pairs, then the &7F marker
    for (int i = 0; i < kHeaderPeriods; ++i) {
      emitter.zero((i % 4) == 0);
      emitter.one();
    }
    emitter.zero(true);
    for (int i = 0; i < 7; ++i) {
      emitter.one();
    }
    for (const auto value : payload) {
      emitter.byte(value);
    }
    emitter.samples(kBlockGapSamples, true); // the end-of-block marker
    const auto name = header_name(payload);
    std::string title;
    if (!name.empty()) {
      file_name = name;
      title = "\"" + name + "\" header";
    } else if (!file_name.empty()) {
      title = "\"" + file_name + "\" data, " + std::to_string(payload.size()) + " bytes";
    } else {
      title = "Data, " + std::to_string(payload.size()) + " bytes";
    }
    block.add_info(TapeInfo::Title, title);
    out.push_back(std::move(block));
  }
  return out;
}

} // namespace vitrine::devices
