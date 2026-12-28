// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/analysis/fsk_reader.h"

#include <algorithm>
#include <cstddef>
#include <optional>

namespace vitrine::devices {

namespace {

// The recording's half waves one after the other. Neighbours of one level are one: a WAV's reader may cut a long one up.
class HalfWaves {
public:
  explicit HalfWaves(std::span<const TapeBlock> tape) : tape_(tape) { next(); }

  [[nodiscard]] bool more() const { return length_ > 0; }
  [[nodiscard]] std::int64_t start() const { return start_; }
  [[nodiscard]] std::int64_t length() const { return length_; }

  void next() {
    start_ += length_;
    length_ = 0;
    bool level = false;
    while (const auto pulse = peek()) {
      if (length_ > 0 && pulse->level != level) {
        break;
      }
      level = pulse->level;
      length_ += pulse->length;
      ++pulse_;
      last_level_ = level;
    }
  }

private:
  struct Pulse {
    int length = 0;
    bool level = false;
  };

  std::optional<Pulse> peek() {
    while (block_ < tape_.size() && pulse_ >= tape_[block_].periods.size()) {
      ++block_;
      pulse_ = 0;
    }
    if (block_ >= tape_.size()) {
      return std::nullopt;
    }
    const auto& block = tape_[block_];
    const bool level = pulse_ < block.levels.size() ? block.levels[pulse_] != 0 : !last_level_;
    return Pulse{block.periods[pulse_], level};
  }

  std::span<const TapeBlock> tape_;
  std::size_t block_ = 0;
  std::size_t pulse_ = 0;
  bool last_level_ = false;
  std::int64_t start_ = 0;
  std::int64_t length_ = 0;
};

} // namespace

std::vector<std::uint8_t> read_fsk(std::span<const TapeBlock> tape, const FskTones& tones, std::size_t limit) {
  const std::int64_t middle = (tones.short_half_wave + tones.long_half_wave) / 2;
  const std::int64_t longest = std::int64_t{tones.long_half_wave} * 3 / 2;
  std::vector<std::uint8_t> bytes;
  HalfWaves waves(tape);
  const auto low = [&] { return waves.length() > middle && waves.length() <= longest; };
  const auto high = [&] { return waves.length() <= middle; };
  const auto zero = [&] { return tones.inverted ? high() : low(); };
  const auto one = [&] { return tones.inverted ? low() : high(); };
  while (waves.more() && bytes.size() < limit) {
    while (waves.more() && !one()) { // a byte begins where the ones end
      waves.next();
    }
    while (waves.more() && !zero()) {
      waves.next();
    }
    const auto begins = waves.start();
    unsigned value = 0;
    bool good = true;
    constexpr int kStop = 9;
    for (int bit = 0; bit <= kStop && good; ++bit) {
      const auto at = begins + (std::int64_t{tones.bit} * (2 * bit + 1)) / 2;
      while (waves.more() && waves.start() + waves.length() <= at) {
        waves.next();
      }
      good = waves.more() && (one() || zero()) && (bit != 0 || zero()) && (bit != kStop || one());
      if (bit > 0 && bit < kStop && one()) {
        value |= 1U << (bit - 1);
      }
    }
    if (good) {
      bytes.push_back(static_cast<std::uint8_t>(value));
    }
  }
  return bytes;
}

} // namespace vitrine::devices
