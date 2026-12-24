// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/basicmaster/tape_input.h"

namespace vitrine::cores::basicmaster {
namespace {

constexpr int kBaud = 300;

} // namespace

// Half a wave of each tone is 1/4800 and 1/2400 of a second; the limit is 3/9600, between the two.
TapeInput::TapeInput(int clock_hz)
    : longest_one_(std::int64_t{clock_hz} * 3 / 9600), bit_(std::int64_t{4} * clock_hz / kBaud) {}

void TapeInput::reset() {
  level_ = false;
  one_ = true;
  edge_ = 0;
}

void TapeInput::run(bool level, std::int64_t clock) {
  const std::int64_t length = clock - edge_;
  if (level != level_) {
    level_ = level;
    edge_ = clock;
    one_ = length <= longest_one_;
  } else if (length > longest_one_) {
    one_ = false;
  }
}

std::optional<std::int64_t> TapeInput::take_half_wave(devices::TapeDeck& deck, std::int64_t clock) {
  const bool level = deck.ear_bit(clock);
  std::int64_t length = 0;
  do {
    const std::int64_t rest = deck.cycles_to_next_edge(clock);
    if (rest < 0) {
      return std::nullopt;
    }
    length += rest;
    deck.skip_edge(clock, 0);
  } while (deck.playing() && deck.ear_bit(clock) == level);
  return length;
}

std::optional<std::uint8_t> TapeInput::take_byte(devices::TapeDeck& deck, std::int64_t clock) const {
  std::optional<std::int64_t> half_wave;
  do {
    half_wave = take_half_wave(deck, clock);
  } while (half_wave && *half_wave <= longest_one_);

  // That was the first of the start bit. The others are read in their middles, in quarters of a cycle.
  int value = 0;
  std::int64_t gone = half_wave ? *half_wave * 4 : 0;
  std::int64_t middle = bit_ + bit_ / 2;
  for (int bit = 0; bit < 8 && half_wave; ++bit) {
    while (half_wave && gone < middle) {
      half_wave = take_half_wave(deck, clock);
      gone += half_wave ? *half_wave * 4 : 0;
    }
    if (half_wave && *half_wave <= longest_one_) {
      value |= 1 << bit;
    }
    middle += bit_;
  }
  if (!half_wave) {
    return std::nullopt;
  }
  if (gone < middle) {
    deck.advance(clock, (middle - gone) / 4);
  }
  return static_cast<std::uint8_t>(value);
}

void TapeInput::sync_state(emu::StateArchive& archive) {
  archive.section("tape_input", 1, [&] {
    archive.sync("level", level_);
    archive.sync("one", one_);
    archive.sync("edge", edge_);
  });
}

} // namespace vitrine::cores::basicmaster
