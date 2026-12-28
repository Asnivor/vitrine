// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The layout is documented by MAME's src/lib/formats/phc25_cas.cpp (BSD-3-Clause, Robbbert); the signal's times are
// those of the ROM's CSAVE. No code was taken.

#include "devices/storage/tape/formats/phc_tape/phc_tape.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr std::size_t kKindBytes = 10;
constexpr std::int64_t kTapeHz = 3'500'000;
constexpr std::int64_t kHalvesPerSecond = 4800; // of a one's two waves of 2400 Hz
constexpr int kFirstLeader = 3000;              // ones: 2.5 s
constexpr int kSecondLeader = 1630;
constexpr int kStopBits = 4;
constexpr int kTrailingZeros = 11; // CSAVE's own end; the file may have some of them already

class Signal {
public:
  Signal() {
    block_.type = TapeBlockType::DirectRecording;
    block_.initial_level = false;
  }

  void bit(bool one) {
    if (one) {
      half(true, 1);
      half(false, 1);
      half(true, 1);
      half(false, 1);
    } else {
      half(true, 2);
      half(false, 2);
    }
  }
  void leader(int ones) {
    for (int count = 0; count < ones; ++count) {
      bit(true);
    }
  }
  void byte(std::uint8_t value) {
    bit(false);
    for (int index = 0; index < 8; ++index) {
      bit(((value >> index) & 1) != 0);
    }
    leader(kStopBits);
  }

  TapeBlock take(std::span<const std::uint8_t> data) {
    block_.data.assign(data.begin(), data.end());
    block_.add_info(TapeInfo::DataBytes, std::to_string(data.size()) + " Bytes");
    return std::move(block_);
  }
  TapeBlock& block() { return block_; }

private:
  void half(bool level, int units) {
    units_ += units;
    const std::int64_t end = units_ * kTapeHz / kHalvesPerSecond;
    block_.add_period(static_cast<int>(end - at_), level);
    at_ = end;
  }

  TapeBlock block_;
  std::int64_t units_ = 0;
  std::int64_t at_ = 0;
};

} // namespace

bool is_phc_tape(std::span<const std::uint8_t> data) {
  if (data.size() <= kPhcHeaderSize) {
    return false;
  }
  const std::uint8_t kind = data[0];
  const bool known = kind == kPhcBasic || kind == kPhcScreen || kind == kPhcOther;
  const auto of_kind = [kind](std::uint8_t value) { return value == kind; };
  // (a disk or a ROM can start with a run of the same byte: a tape's name comes after ten)
  return known && std::ranges::all_of(data.first(kKindBytes), of_kind) &&
         !std::ranges::all_of(data.first(kPhcHeaderSize), of_kind);
}

std::vector<TapeBlock> read_phc_tape(std::span<const std::uint8_t> data) {
  if (!is_phc_tape(data)) {
    throw TapeFormatError("Not a PHC-25 tape file");
  }
  const auto header = data.first(kPhcHeaderSize);
  auto contents = data.subspan(kPhcHeaderSize);
  if (contents.back() == 0xFF) { // a mark of the file's end that isn't on the tape
    contents = contents.first(contents.size() - 1);
  }

  std::vector<TapeBlock> blocks;
  Signal start;
  start.leader(kFirstLeader);
  std::for_each(header.begin(), header.end(), [&](std::uint8_t value) { start.byte(value); });
  std::string name;
  for (const std::uint8_t character : header.subspan(kKindBytes)) {
    if (character >= 0x20 && character < 0x7F) {
      name += static_cast<char>(character);
    }
  }
  start.block().add_info(TapeInfo::Program, name);
  blocks.push_back(start.take(header));

  Signal body;
  body.leader(kSecondLeader);
  std::for_each(contents.begin(), contents.end(), [&](std::uint8_t value) { body.byte(value); });
  for (int count = 0; count < kTrailingZeros; ++count) {
    body.byte(0);
  }
  blocks.push_back(body.take(contents));
  return blocks;
}

} // namespace vitrine::devices
