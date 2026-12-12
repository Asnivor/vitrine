// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/oric_tap/oric_tap.h"

#include <algorithm>
#include <cstdio>

namespace vitrine::devices {

namespace {

// The ROM's half-cycles: T1's latch &D0 or &1A0, and two cycles of reload (3.5 MHz T-states)
constexpr int kShort = 210 * 7 / 2;  // 735
constexpr int kLong = 418 * 7 / 2;   // 1463
constexpr int kTstatesPerMs = 3500;

class Writer {
public:
  explicit Writer(TapeBlock& block) : b_(block) {}

  void half(int tstates) {
    b_.add_period(tstates, level_);
    level_ = !level_;
  }
  void silence(int ms) {
    // a run of the level the line rests at: no edge
    b_.add_period(ms * kTstatesPerMs, level_);
  }
  void bit(bool one) {
    half(kShort);
    half(one ? kShort : kLong);
  }
  void byte(std::uint8_t v) {
    half(kShort);  // the ROM's wait for T1 before each byte (E6C0)
    bit(false);
    int ones = 0;
    for (int i = 0; i < 8; ++i) {
      const bool one = ((v >> i) & 1) != 0;
      ones += one ? 1 : 0;
      bit(one);
    }
    bit((ones & 1) == 0);
    for (int i = 0; i < 3; ++i) {
      bit(true);
    }
  }

private:
  TapeBlock& b_;
  bool level_ = true;
};

std::string printable(const std::string& s) {
  std::string out;
  for (const char c : s) {
    out += c >= 32 && c < 127 ? c : '?';
  }
  return out;
}

} // namespace

bool is_oric_tap(std::span<const std::uint8_t> image) {
  std::size_t i = 0;
  while (i < image.size() && image[i] == 0x16) {
    ++i;
  }
  return i >= 1 && i < image.size() && image[i] == 0x24 && image.size() >= i + 11;
}

std::vector<OricTapFile> parse_oric_tap(std::span<const std::uint8_t> image) {
  std::vector<OricTapFile> files;
  std::size_t i = 0;
  while (i < image.size()) {
    // the sync bytes and the &24
    if (image[i] != 0x16) {
      ++i;
      continue;
    }
    while (i < image.size() && image[i] == 0x16) {
      ++i;
    }
    if (i >= image.size() || image[i] != 0x24) {
      continue;
    }
    ++i;
    if (i + 9 > image.size()) {
      break;
    }
    OricTapFile f;
    f.offset = i;
    f.header.assign(image.begin() + static_cast<std::ptrdiff_t>(i), image.begin() + static_cast<std::ptrdiff_t>(i + 9));
    f.type = f.header[2];
    f.autorun = f.header[3];
    f.end = static_cast<std::uint16_t>(f.header[4] << 8 | f.header[5]);
    f.start = static_cast<std::uint16_t>(f.header[6] << 8 | f.header[7]);
    i += 9;
    while (i < image.size() && image[i] != 0 && f.name.size() < 64) {
      f.name += static_cast<char>(image[i++]);
    }
    if (i < image.size()) {
      ++i;  // the name's 0
    }
    const std::size_t length = f.end >= f.start ? static_cast<std::size_t>(f.end - f.start) + 1 : 0;
    const std::size_t have = std::min(length, image.size() - i);
    f.data.assign(image.begin() + static_cast<std::ptrdiff_t>(i), image.begin() + static_cast<std::ptrdiff_t>(i + have));
    i += have;
    files.push_back(std::move(f));
  }
  return files;
}

std::vector<TapeBlock> read_oric_tap(std::span<const std::uint8_t> image) {
  std::vector<TapeBlock> blocks;
  for (const auto& f : parse_oric_tap(image)) {
    TapeBlock b;
    b.type = TapeBlockType::OricData;
    b.initial_level = true;
    Writer w(b);
    w.silence(500);
    for (int i = 0; i < 259; ++i) {
      w.byte(0x16);
    }
    w.byte(0x24);
    for (const auto h : f.header) {
      w.byte(h);
    }
    for (const char c : f.name) {
      w.byte(static_cast<std::uint8_t>(c));
    }
    w.byte(0);
    for (int i = 0; i < 6; ++i) {
      w.half(kShort);  // the ROM's 1.28 ms pause, T1 still running
    }
    for (const auto d : f.data) {
      w.byte(d);
    }
    w.half(kShort);
    w.silence(1000);
    b.data = f.data;
    b.add_info(TapeInfo::Program, printable(f.name.empty() ? std::string("(no name)") : f.name));
    char text[96];
    std::snprintf(text, sizeof text, "%s %04X-%04X%s", f.machine_code() ? "Code" : "BASIC", f.start, f.end,
                  f.autorun != 0 ? ", runs" : "");
    b.add_info(TapeInfo::Type, text);
    b.add_info(TapeInfo::DataLength, std::to_string(f.data.size()));
    blocks.push_back(std::move(b));
  }
  return blocks;
}

} // namespace vitrine::devices
