// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/h8t/h8t.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <cstddef>
#include <string>

namespace vitrine::devices {
namespace {

constexpr std::uint8_t kSync = 0x16;
constexpr std::uint8_t kStart = 0x02;

// Time in half cycles of 2400 Hz, sixteen to a bit.
class Signal {
public:
  explicit Signal(TapeBlock& block) : block_(block) { block.initial_level = level_; }

  void byte(std::uint8_t value) {
    bit(false);
    for (int index = 0; index < 8; ++index) {
      bit(((value >> index) & 1) != 0);
    }
    bit(true);
  }
  void bit(bool one) {
    constexpr int kHalvesPerBit = 16;
    const int length = one ? 1 : 2;
    for (int at = 0; at < kHalvesPerBit; at += length) {
      half_cycle(length);
    }
  }

private:
  void half_cycle(int length) {
    const std::int64_t start = time();
    halves_ += length;
    block_.add_period(static_cast<int>(time() - start), level_);
    level_ = !level_;
  }
  [[nodiscard]] std::int64_t time() const {
    constexpr std::int64_t kTapeClock = 3'500'000;
    constexpr std::int64_t kHalvesPerSecond = 4800;
    return halves_ * kTapeClock / kHalvesPerSecond;
  }

  TapeBlock& block_;
  std::int64_t halves_ = 0;
  bool level_ = false;
};

} // namespace

bool is_h8t(std::span<const std::uint8_t> image) {
  constexpr std::ptrdiff_t kFewestSyncs = 10; // that the monitor asks for
  const auto end = std::ranges::find_if(image, [](std::uint8_t byte) { return byte != kSync; });
  return end != image.end() && *end == kStart && end - image.begin() >= kFewestSyncs;
}

std::vector<TapeBlock> read_h8t(std::span<const std::uint8_t> image) {
  constexpr int kLeaderBits = 300; // a second
  if (!is_h8t(image)) {
    throw TapeFormatError("Not an H8T tape");
  }
  std::vector<TapeBlock> blocks(1);
  TapeBlock& block = blocks.front();
  block.type = TapeBlockType::CasData;
  block.add_info(TapeInfo::Title, "Heath tape, " + std::to_string(image.size()) + " characters");
  Signal signal(block);
  for (int count = 0; count < kLeaderBits; ++count) {
    signal.bit(true);
  }
  for (const std::uint8_t byte : image) {
    signal.byte(byte);
  }
  for (int count = 0; count < kLeaderBits; ++count) {
    signal.bit(true);
  }
  return blocks;
}

} // namespace vitrine::devices
