// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The MSX's .CAS: the bytes the BIOS writes to tape (TAPOUT), with an 8-byte marker (&1F &A6 &DE &BA &CC &13 &7D
// &74) where each of its headers was, the marker aligned to an 8-byte boundary in the file (padding before it).
// What the tape carries is not in the file, so it is made the way the BIOS makes it (the MSX Technical Data Book's
// cassette interface, and the BIOS's TAPOON and TAPOUT):
//   - FSK at 1200 baud: a 0 is one cycle of 1200 Hz, a 1 two cycles of 2400 Hz;
//   - each byte a start bit (0), its eight bits least significant first, and two stop bits (1);
//   - before each block a header: 2400 Hz for about 1.7 seconds before a file's first block (the "long header"
//     TAPOON writes when A is not zero), about 0.4 s before the others (the short one), after a pause.
// A block whose data starts with ten bytes of &D0, &D3 or &EA (BLOAD, CSAVE and ASCII files' type marks) is a
// file's first block, so it gets the long header and a longer pause before it.

#include "devices/storage/tape/formats/tape_formats.h"

#include <array>
#include <cstdio>
#include <string>

namespace vitrine::devices {

namespace {

constexpr std::array<std::uint8_t, 8> kMarker = {0x1F, 0xA6, 0xDE, 0xBA, 0xCC, 0x13, 0x7D, 0x74};

// half-cycles in 3.5 MHz T-states (the deck's reference): 1200 Hz and 2400 Hz
constexpr double kHalf1200 = 3'500'000.0 / 2400.0;
constexpr double kHalf2400 = 3'500'000.0 / 4800.0;
// the headers' lengths, in 2400 Hz cycles (the BIOS's: 16000 long, 4000 short)
constexpr int kLongHeader = 16000;
constexpr int kShortHeader = 4000;

bool marker_at(std::span<const std::uint8_t> d, std::size_t i) {
  if (i + kMarker.size() > d.size()) {
    return false;
  }
  for (std::size_t k = 0; k < kMarker.size(); ++k) {
    if (d[i + k] != kMarker[k]) {
      return false;
    }
  }
  return true;
}

// The type of file a block starts, from its first ten bytes, or "" if it doesn't start one.
std::string file_type(std::span<const std::uint8_t> data) {
  if (data.size() < 16) {
    return {};
  }
  const auto mark = data[0];
  for (std::size_t i = 1; i < 10; ++i) {
    if (data[i] != mark) {
      return {};
    }
  }
  switch (mark) {
  case 0xD0:
    return "binary (BLOAD)";
  case 0xD3:
    return "BASIC (CLOAD)";
  case 0xEA:
    return "ASCII (LOAD)";
  default:
    return {};
  }
}

// A period at `half` T-states with the running fraction carried, so a long run keeps its exact rate.
struct Emitter {
  TapeBlock& b;
  double carry = 0.0;
  void half(double t) {
    carry += t;
    const int whole = static_cast<int>(carry);
    carry -= whole;
    b.periods.push_back(whole);
  }
  void bit(bool one) {
    if (one) {
      for (int i = 0; i < 4; ++i)
        half(kHalf2400);
    } else {
      half(kHalf1200);
      half(kHalf1200);
    }
  }
  void byte(std::uint8_t v) {
    bit(false);
    for (int i = 0; i < 8; ++i)
      bit(((v >> i) & 1) != 0);
    bit(true);
    bit(true);
  }
};

} // namespace

bool is_msx_cas(std::span<const std::uint8_t> data) { return marker_at(data, 0); }

std::vector<TapeBlock> read_msx_cas(std::span<const std::uint8_t> data) {
  if (!is_msx_cas(data)) {
    throw TapeFormatError("Not an MSX CAS file: it doesn't start with a header marker");
  }
  // where each marker is (on an 8-byte boundary)
  std::vector<std::size_t> markers;
  for (std::size_t i = 0; i + kMarker.size() <= data.size(); i += 8) {
    if (marker_at(data, i)) {
      markers.push_back(i);
    }
  }
  std::vector<TapeBlock> out;
  std::string file_name;
  for (std::size_t m = 0; m < markers.size(); ++m) {
    const auto begin = markers[m] + kMarker.size();
    const auto end = m + 1 < markers.size() ? markers[m + 1] : data.size();
    const auto payload = data.subspan(begin, end - begin);
    const auto type = file_type(payload);
    TapeBlock b;
    b.type = TapeBlockType::MsxCasData;
    b.data.assign(payload.begin(), payload.end());
    // the pause before it (silence: the level held low), then the header and the bytes
    const bool first = !type.empty();
    b.pause_ms = 0;
    b.initial_level = false;
    Emitter e{b};
    e.half(3'500'000.0 * (first ? 2.0 : 1.0)); // the motor's gap before the header
    const int header = first ? kLongHeader : kShortHeader;
    for (int i = 0; i < header * 2; ++i) {
      e.half(kHalf2400);
    }
    for (const auto v : payload) {
      e.byte(v);
    }
    // levels: the gap low, then alternating from high
    b.levels.resize(b.periods.size());
    for (std::size_t i = 0; i < b.levels.size(); ++i) {
      b.levels[i] = i == 0 ? 0 : static_cast<std::uint8_t>(i & 1);
    }
    std::string title;
    if (first) {
      file_name.assign(payload.begin() + 10, payload.begin() + 16);
      while (!file_name.empty() && (file_name.back() == ' ' || file_name.back() == 0)) {
        file_name.pop_back();
      }
      title = "\"" + file_name + "\" " + type + " header";
    } else {
      title = (file_name.empty() ? std::string("Data") : "\"" + file_name + "\" data") + ", " +
              std::to_string(payload.size()) + " bytes";
    }
    b.add_info(TapeInfo::Title, title);
    out.push_back(std::move(b));
  }
  return out;
}

} // namespace vitrine::devices
