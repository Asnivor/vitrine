// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// After the JR-200 ROM's own routines (E3C3h, E3EBh and the half wave's at E3F4h).

#include "cores/jr200/tape_loader.h"

#include <algorithm>
#include <array>
#include <optional>

namespace vitrine::cores::jr200 {
namespace {

constexpr std::uint16_t kRomBase = 0xE000;

// CLRA / LDAB D1h / BSR / RORA / LDAB #7 / PSHB / LDAB D2h
constexpr std::array<std::uint8_t, 11> kAfterStartBit = {0x4F, 0xD6, 0xD1, 0x8D, 0x1D, 0x46,
                                                         0xC6, 0x07, 0x37, 0xD6, 0xD2};
constexpr std::uint16_t kToByteRead = 0x1C;

constexpr std::uint8_t kLongTone = 0x20;
// Between half a wave of 2400 Hz, 280 cycles, and one of 1200 Hz, 560: where the ROM's timer runs out.
constexpr std::int64_t kLongHalfWave = 416;
constexpr std::uint8_t kLevelBit = 0x80;
// About how far into a half wave the ROM is when it has found the start bit. Its timer has run since the wave's edge.
constexpr std::int64_t kSinceEdge = 100;

// The next half wave, of which so many cycles have gone: whether a one's tone is believed, or nothing if the tape ran
// out.
std::optional<bool> half_wave(devices::TapeDeck& deck, std::int64_t clock, std::span<std::uint8_t> ram,
                              std::int64_t gone) {
  using Loader = TapeLoader;
  const bool level = deck.ear_bit(clock);
  std::int64_t length = gone;
  do {
    const std::int64_t rest = deck.cycles_to_next_edge(clock);
    if (rest < 0) {
      return std::nullopt;
    }
    length += rest;
    deck.skip_edge(clock, 0);
  } while (deck.playing() && deck.ear_bit(clock) == level);

  const std::uint8_t tone = length > kLongHalfWave ? kLongTone : std::uint8_t{0};
  const int units = tone != 0 ? 2 : 1;
  int bit_left = ram[Loader::kBitLeft];
  if (tone == ram[Loader::kTone]) {
    ram[Loader::kBelieveLeft] = ram[Loader::kBelieve];
    bit_left -= units;
  } else {
    const auto left = static_cast<std::uint8_t>(ram[Loader::kBelieveLeft] - units);
    ram[Loader::kBelieveLeft] = left;
    if (static_cast<std::int8_t>(left) > 0) {
      bit_left -= units;
    } else {
      ram[Loader::kTone] = tone;
      ram[Loader::kBelieveLeft] = ram[Loader::kBelieve];
      bit_left = ram[Loader::kSpeed] != 0 ? 2 : 0;
    }
  }
  ram[Loader::kBitLeft] = static_cast<std::uint8_t>(bit_left);
  return ram[Loader::kTone] == 0;
}

std::optional<bool> finish_bit(devices::TapeDeck& deck, std::int64_t clock, std::span<std::uint8_t> ram,
                               std::uint8_t length, std::int64_t gone = 0) {
  ram[TapeLoader::kBitLeft] = length;
  std::optional<bool> one;
  do {
    one = half_wave(deck, clock, ram, gone);
    gone = 0;
  } while (one && static_cast<std::int8_t>(ram[TapeLoader::kBitLeft]) > 0);
  return one;
}

} // namespace

TapeLoader::TapeLoader(std::span<const std::uint8_t> rom) {
  const auto found = std::search(rom.begin(), rom.end(), kAfterStartBit.begin(), kAfterStartBit.end());
  if (found != rom.end()) {
    start_bit_ = static_cast<std::uint16_t>(kRomBase + (found - rom.begin()));
  }
}

std::uint16_t TapeLoader::byte_read() const { return static_cast<std::uint16_t>(start_bit_ + kToByteRead); }

bool TapeLoader::read_byte(devices::TapeDeck& deck, std::int64_t clock, std::span<std::uint8_t> ram,
                           std::uint8_t& value) const {
  int bits = 0;
  for (int number = 0; number < 8; ++number) {
    const auto one = number == 0 ? finish_bit(deck, clock, ram, ram[kFirstBit], kSinceEdge)
                                 : finish_bit(deck, clock, ram, ram[kBit]);
    if (!one) {
      return false;
    }
    bits |= *one ? 1 << number : 0;
  }
  if (!finish_bit(deck, clock, ram, ram[kFirstBit])) {
    return false;
  }
  value = static_cast<std::uint8_t>(~bits);
  ram[kSum] = static_cast<std::uint8_t>(ram[kSum] + value);
  ram[kLevel] = deck.ear_bit(clock) ? kLevelBit : std::uint8_t{0};
  return true;
}

} // namespace vitrine::cores::jr200
