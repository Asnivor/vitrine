// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/k1801vp037/k1801vp037.h"

namespace vitrine::devices {

namespace {

// Both clocks come from one of 12 MHz; its edges are counted here, 24 million a second.
constexpr std::int64_t kTicksPerChipClock = 4;
constexpr std::int64_t kTicksPerTurn = 8 * kTicksPerChipClock;

// From `value` on, the first number that leaves `phase` when divided by `period`.
constexpr std::int64_t next_with_phase(std::int64_t value, std::int64_t phase, std::int64_t period) {
  return value + ((phase - value) % period + period) % period;
}

// The 4 MHz clock is 12 MHz divided by three: low for two thirds of its period.
constexpr std::int64_t ticks_at_4_mhz(std::int64_t half) { return (half >> 1) * 6 + ((half & 1) != 0 ? 4 : 0); }

} // namespace

void K1801Vp037::power_on() {
  scroll_ = 0;
  begin_frame();
}

void K1801Vp037::begin_frame() {
  next_word_ = 0;
  scroll_loaded_ = false;
}

std::int64_t K1801Vp037::reply_at_3_mhz(std::int64_t strobe) {
  constexpr std::int64_t kTurn = 3;
  constexpr std::int64_t kHalvesPerTurn = 8;
  constexpr std::int64_t kAccess = 8;
  return next_with_phase(strobe, kTurn, kHalvesPerTurn) + kAccess;
}

std::int64_t K1801Vp037::reply_at_4_mhz(std::int64_t strobe) {
  constexpr std::int64_t kTurn = 5;
  constexpr std::int64_t kAccess = 12;
  constexpr std::int64_t kSynchroniser = 3; // the processor takes the reply in at one falling edge and uses it later
  const std::int64_t answered = next_with_phase(ticks_at_4_mhz(strobe), kTurn, kTicksPerTurn) + kAccess;
  std::int64_t edge = strobe & ~std::int64_t{1};
  while (ticks_at_4_mhz(edge) < answered) {
    edge += 2;
  }
  return edge + kSynchroniser;
}

// The offsets put the processor's turn, whose start the two functions above know, at the fifth clock of the eight.
std::int64_t K1801Vp037::clock_at_3_mhz(std::int64_t half) { return half + 2; }

std::int64_t K1801Vp037::clock_at_4_mhz(std::int64_t half) { return (ticks_at_4_mhz(half) + 15) / kTicksPerChipClock; }

void K1801Vp037::sync_state(emu::StateArchive& archive) {
  archive.section("k1801vp037", 1, [&] {
    archive.sync("scroll", scroll_);
    archive.sync("first_line", first_line_);
    archive.sync("scroll_loaded", scroll_loaded_);
    archive.sync("next_word", next_word_);
  });
}

} // namespace vitrine::devices
