// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/deck/tape_deck.h"

#include <cstdint>
#include <span>

namespace vitrine::cores::jr200 {

// The ROM's routine that reads a byte from a cassette, run on the tape's edges alone from the byte's start bit to its
// first stop bit. What lies between the bytes and the blocks still passes in the machine's time: many games start
// themselves by the timer's interrupt in a leader.
class TapeLoader {
public:
  // Where the routine keeps what it knows, in the zero page.
  static constexpr std::uint16_t kBelieve = 0xD0; // how long a new tone has to last to be believed
  static constexpr std::uint16_t kFirstBit = 0xD1;
  static constexpr std::uint16_t kBit = 0xD2;
  static constexpr std::uint16_t kSpeed = 0xCF; // not 0: 600 baud
  static constexpr std::uint16_t kBelieveLeft = 0xD4;
  static constexpr std::uint16_t kBitLeft = 0xD5;
  static constexpr std::uint16_t kTone = 0xD8;
  static constexpr std::uint16_t kLevel = 0xDB;
  static constexpr std::uint16_t kSum = 0xDE;

  // Finds the routine in the 8K of ROM at E000h.
  explicit TapeLoader(std::span<const std::uint8_t> rom);

  // Where the start bit has just been found.
  [[nodiscard]] bool is_start_bit(std::uint16_t address) const { return address == start_bit_; }
  // Where the routine puts the byte on the screen and returns it, in A.
  [[nodiscard]] std::uint16_t byte_read() const;

  // Reads the byte and leaves the cells as the ROM would. False if the tape ran out.
  [[nodiscard]] bool read_byte(devices::TapeDeck& deck, std::int64_t clock, std::span<std::uint8_t> ram,
                               std::uint8_t& value) const;

private:
  std::uint16_t start_bit_ = 0;
};

} // namespace vitrine::cores::jr200
