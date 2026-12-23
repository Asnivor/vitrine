// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/sorcerer_tape/sorcerer_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <format>
#include <optional>

namespace vitrine::devices {

namespace {

using View = std::span<const std::uint8_t>;

constexpr std::size_t kHeader = 16;
constexpr std::size_t kBlock = 256;
constexpr std::size_t kLeastLeader = 8;  // of the 100 zeros the monitor writes
constexpr std::size_t kMostJunk = 1024;  // before the first file
constexpr std::uint8_t kMark = 0x01;     // ends a leader
constexpr std::uint8_t kHeaderId = 0x55; // after the name

struct Mark {
  std::size_t leader; // where its zeros start
  std::size_t after;  // the byte after the 1
};

// The next leader and its mark.
std::optional<Mark> next_mark(View d, std::size_t from) {
  std::size_t zeros = 0;
  for (std::size_t i = from; i < d.size(); ++i) {
    if (d[i] == 0) {
      ++zeros;
      continue;
    }
    if (d[i] == kMark && zeros >= kLeastLeader) {
      return Mark{i - zeros, i + 1};
    }
    zeros = 0;
  }
  return std::nullopt;
}

std::optional<Mark> next_header(View d, std::size_t from) {
  for (auto mark = next_mark(d, from); mark; mark = next_mark(d, mark->after)) {
    if (mark->after + kHeader < d.size() && d[mark->after + 5] == kHeaderId &&
        sorcerer_tape_check(d.subspan(mark->after, kHeader)) == d[mark->after + kHeader]) {
      return mark;
    }
  }
  return std::nullopt;
}

// The cassette interface's signal at 1200 baud: a cell of 16 ticks of 110 CPU cycles, in which a 1 changes a quarter and
// three quarters of the way through and a 0 in the middle.
class Signal {
public:
  explicit Signal(TapeBlock& block) : block_(block) {}

  void bit(bool one) {
    if (one) {
      change(quarters_ + 1);
      change(quarters_ + 3);
    } else {
      change(quarters_ + 2);
    }
    quarters_ += 4;
  }

  void byte(std::uint8_t value) {
    bit(false);
    for (int i = 0; i < 8; ++i) {
      bit((value >> i & 1) != 0);
    }
    bit(true);
    bit(true);
  }

  void ones(int count) {
    for (int i = 0; i < count; ++i) {
      bit(true);
    }
  }

private:
  void change(std::int64_t quarter) {
    constexpr std::int64_t kQuarterCycles = 4 * 110;
    constexpr std::int64_t kCpuHz = 12'638'000 / 6;
    constexpr std::int64_t kTapeHz = 3'500'000;
    const auto at = (quarter * kQuarterCycles * kTapeHz + kCpuHz / 2) / kCpuHz;
    block_.add_period(static_cast<int>(at - last_), level_);
    last_ = at;
    level_ = !level_;
  }

  TapeBlock& block_;
  std::int64_t quarters_ = 0, last_ = 0;
  bool level_ = false;
};

} // namespace

std::uint8_t sorcerer_tape_check(View bytes) {
  std::uint8_t check = 0;
  for (const auto b : bytes) {
    check = static_cast<std::uint8_t>(~(b - check));
  }
  return check;
}

bool is_sorcerer_tape(View image) {
  const auto first = next_header(image, 0);
  return first && first->leader <= kMostJunk;
}

std::vector<SorcererFile> sorcerer_tape_files(View image) {
  std::vector<SorcererFile> files;
  for (auto mark = next_header(image, 0); mark; mark = next_header(image, files.back().end)) {
    const auto h = image.subspan(mark->after, kHeader);
    const auto word = [&](std::size_t at) { return static_cast<std::uint16_t>(h[at] | h[at + 1] << 8); };
    auto& f = files.emplace_back();
    for (std::size_t i = 0; i < 5; ++i) {
      f.name += h[i] >= 0x20 && h[i] < 0x7F ? static_cast<char>(h[i]) : '?';
    }
    f.name.erase(f.name.find_last_not_of(' ') + 1);
    f.type = h[6];
    f.load = word(9);
    f.start = word(11);
    f.begin = mark->leader;
    f.end = mark->after + kHeader + 1;
    // the data's leader follows at once
    std::size_t at = f.end;
    while (at < image.size() && image[at] == 0) {
      ++at;
    }
    if (at == image.size() || image[at] != kMark || at - f.end < kLeastLeader) {
      f.cut_short = true;
      continue;
    }
    ++at;
    for (std::size_t left = word(7); left > 0;) {
      const auto count = std::min({left, kBlock, image.size() - at});
      const auto block = image.subspan(at, count);
      f.data.insert(f.data.end(), block.begin(), block.end());
      at += count;
      left -= count;
      if (at == image.size()) { // the check at least is missing
        f.cut_short = true;
        break;
      }
      f.bad_blocks += sorcerer_tape_check(block) != image[at] ? 1 : 0;
      ++at;
    }
    f.end = at;
  }
  return files;
}

std::vector<TapeBlock> read_sorcerer_tape(View image) {
  constexpr int kLeadIn = 4200; // bits, 3.5 seconds: the monitor lets the tape run for 3.2 before it listens
  constexpr int kLeadOut = 120;
  std::vector<TapeBlock> blocks;
  for (const auto& f : sorcerer_tape_files(image)) {
    auto& block = blocks.emplace_back();
    block.type = TapeBlockType::CasData;
    block.initial_level = false;
    const auto bytes = image.subspan(f.begin, f.end - f.begin);
    block.data.assign(bytes.begin(), bytes.end());
    block.add_info(TapeInfo::Title, std::format("\"{}\", {} bytes", f.name, f.data.size()));
    block.add_info(TapeInfo::Program, f.name);
    block.add_info(TapeInfo::Type, f.basic() ? "BASIC" : "Machine code");
    block.add_info(TapeInfo::DataBytes, std::to_string(f.data.size()));
    Signal signal(block);
    signal.ones(kLeadIn);
    for (const auto b : bytes) {
      signal.byte(b);
    }
    signal.ones(kLeadOut);
  }
  if (blocks.empty()) {
    throw TapeFormatError("Not a Sorcerer tape: it holds no file with a header");
  }
  return blocks;
}

} // namespace vitrine::devices
