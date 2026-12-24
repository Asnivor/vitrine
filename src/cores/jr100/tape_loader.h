// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/deck/tape_deck.h"

#include <cstdint>
#include <optional>
#include <span>

namespace vitrine::cores::jr100 {

// The ROM's two routines that read a cassette, run on the tape's edges alone instead of by the processor: the machine
// calls them where the ROM would have begun its own, and the tape moves on without the machine's time passing.
class TapeLoader {
public:
  // The routines' cells in the zero page, which they leave as the ROM would.
  static constexpr std::uint16_t kHalvesLeft = 0x70; // until the tone is believed to have changed
  static constexpr std::uint16_t kBitLeft = 0x71;    // half waves of a one until the bit ends
  static constexpr std::uint16_t kTone = 0x72;       // 20h for a zero's
  static constexpr std::uint16_t kSum = 0x73;
  static constexpr std::uint16_t kByte = 0x76; // inverted
  static constexpr std::uint16_t kByteShown = 0xC11F; // on the screen's first line

  // Finds the routines in the 8K of ROM at E000h. The JR-100's two ROMs have them at different addresses.
  explicit TapeLoader(std::span<const std::uint8_t> rom);

  [[nodiscard]] bool is_byte_reader(std::uint16_t address) const { return address == byte_reader_; }
  [[nodiscard]] bool is_leader_finder(std::uint16_t address) const { return address == leader_finder_; }

  struct Cells {
    std::uint8_t halves_left = 0;
    std::uint8_t bit_left = 0;
    std::uint8_t tone = 0;
  };
  // Reads the next byte, or nothing if the tape ran out.
  [[nodiscard]] std::optional<std::uint8_t> read_byte(devices::TapeDeck& deck, std::int64_t clock, Cells& cells) const;
  // Looks for `count` times 255 ones in a row. False if the tape ran out.
  [[nodiscard]] bool find_leader(devices::TapeDeck& deck, std::int64_t clock, int count, Cells& cells) const;

private:
  // Takes half waves until the bit is over; whether its tone is a zero's. Nothing: the tape ran out.
  [[nodiscard]] static std::optional<bool> finish_bit(devices::TapeDeck& deck, std::int64_t clock, Cells& cells);
  [[nodiscard]] static std::optional<bool> half_wave(devices::TapeDeck& deck, std::int64_t clock, Cells& cells);

  std::uint16_t byte_reader_ = 0;
  std::uint16_t leader_finder_ = 0;
};

} // namespace vitrine::cores::jr100
