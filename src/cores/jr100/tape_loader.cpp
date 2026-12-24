// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// After the JR-100 ROM's own routines (FE0Eh, FE47h and the half wave's at FE78h in BASIC 1.0).

#include "cores/jr100/tape_loader.h"

#include <algorithm>
#include <array>
#include <cstddef>

namespace vitrine::cores::jr100 {
namespace {

constexpr std::uint16_t kRomBase = 0xE000;

// How the routines begin: PSHB / BSR / TSTA / BEQ / LDAB #8 / LDAA #10 / STAA 71h, with the half wave's routine 67h on;
// and STAB 75h / LDAA #32 / STAA 72h / LDAA #4 / STAA 70h / LDAA 75h.
constexpr std::array<std::uint8_t, 12> kByteReader = {0x37, 0x8D, 0x67, 0x4D, 0x27, 0xFB,
                                                      0xC6, 0x08, 0x86, 0x0A, 0x97, 0x71};
constexpr std::array<std::uint8_t, 12> kLeaderFinder = {0xD7, 0x75, 0x86, 0x20, 0x97, 0x72,
                                                        0x86, 0x04, 0x97, 0x70, 0x96, 0x75};

constexpr std::uint8_t kZeroTone = 0x20;
constexpr std::uint8_t kHalvesToBelieve = 4;
constexpr std::uint8_t kFirstBit = 10; // half waves of a one: the start bit's, with a quarter of the next bit
constexpr std::uint8_t kBit = 8;
constexpr int kOnesInRow = 255;
// Between a one's half wave, 190 cycles, and a zero's, 380: where the ROM's timer 2 runs out.
constexpr std::int64_t kLongHalfWave = 285;

std::uint16_t find(std::span<const std::uint8_t> rom, std::span<const std::uint8_t> bytes) {
  const auto found = std::search(rom.begin(), rom.end(), bytes.begin(), bytes.end());
  return found == rom.end() ? std::uint16_t{0} : static_cast<std::uint16_t>(kRomBase + (found - rom.begin()));
}

} // namespace

TapeLoader::TapeLoader(std::span<const std::uint8_t> rom)
    : byte_reader_(find(rom, kByteReader)), leader_finder_(find(rom, kLeaderFinder)) {}

std::optional<bool> TapeLoader::half_wave(devices::TapeDeck& deck, std::int64_t clock, Cells& cells) {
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

  const std::uint8_t tone = length > kLongHalfWave ? kZeroTone : std::uint8_t{0};
  const int units = tone != 0 ? 2 : 1;
  if (tone != cells.tone) {
    const int left = static_cast<std::int8_t>(cells.halves_left) - units;
    cells.halves_left = static_cast<std::uint8_t>(left);
    if (left <= 0) {
      cells.tone = tone;
      cells.halves_left = kHalvesToBelieve;
    }
  } else {
    cells.halves_left = kHalvesToBelieve;
  }
  cells.bit_left = static_cast<std::uint8_t>(cells.bit_left - units);
  return cells.tone != 0;
}

std::optional<bool> TapeLoader::finish_bit(devices::TapeDeck& deck, std::int64_t clock, Cells& cells) {
  std::optional<bool> zero;
  do {
    zero = half_wave(deck, clock, cells);
  } while (zero && static_cast<std::int8_t>(cells.bit_left) > 0);
  return zero;
}

std::optional<std::uint8_t> TapeLoader::read_byte(devices::TapeDeck& deck, std::int64_t clock, Cells& cells) const {
  std::optional<bool> zero;
  do {
    zero = half_wave(deck, clock, cells);
  } while (zero && !*zero);
  int value = 0;
  cells.bit_left = kFirstBit;
  for (int bit = 0; bit < 8 && zero; ++bit) {
    zero = finish_bit(deck, clock, cells);
    if (zero && !*zero) {
      value |= 1 << bit;
    }
    cells.bit_left = bit < 7 ? kBit : kFirstBit;
  }
  if (!zero || !finish_bit(deck, clock, cells)) {
    return std::nullopt;
  }
  return static_cast<std::uint8_t>(value);
}

bool TapeLoader::find_leader(devices::TapeDeck& deck, std::int64_t clock, int count, Cells& cells) const {
  cells.tone = kZeroTone;
  cells.halves_left = kHalvesToBelieve;
  int ones = 0;
  while (ones < count * kOnesInRow) {
    cells.bit_left = kBit;
    const auto zero = finish_bit(deck, clock, cells);
    if (!zero) {
      return false;
    }
    ones = *zero ? 0 : ones + 1;
  }
  return true;
}

} // namespace vitrine::cores::jr100
