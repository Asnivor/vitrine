// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// National Semiconductor's NMC93C46, 64 words of 16 bits of electrically erasable memory on a three-wire serial line
// ("NMC93C06/C46" data sheet). With the chip selected, each rising edge of the clock takes a bit: a one to start, two
// of opcode and six of address, from the highest, and for a write sixteen of data. A read gives a zero, then the word,
// and goes on to the next one for as long as it is clocked. Writing starts when the chip is deselected; here it is over
// at once, so the ready line that follows is always high.
//
// The chips with an ORG pin (93LC46A and B, for one) can be wired as 128 bytes instead: an address has seven bits then,
// and the data eight.
class Nmc93c46 {
public:
  static constexpr std::size_t kWords = 64;
  enum class Organisation : std::uint8_t { kWords, kBytes };

  Nmc93c46() : Nmc93c46(Organisation::kWords) {}
  explicit Nmc93c46(Organisation organisation)
      : address_bits_(organisation == Organisation::kBytes ? 7 : 6),
        cell_bits_(organisation == Organisation::kBytes ? 8 : 16) {
    words_.fill(0xFFFF);
  }

  void set_lines(bool select, bool clock, bool data);
  [[nodiscard]] bool output() const { return output_; }

  // What it keeps with the power off. Of two bytes, the first is a word's upper half.
  [[nodiscard]] const std::array<std::uint16_t, kWords>& words() const { return words_; }
  void set_words(const std::array<std::uint16_t, kWords>& words) { words_ = words; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Phase : std::uint8_t { kIdle, kCommand, kReading, kWriting, kWritten };

  void take_bit(bool data);
  void run_command();
  void commit();
  [[nodiscard]] std::uint32_t read_cell() const;
  void write_cell(std::uint32_t value);

  int address_bits_;
  int cell_bits_;
  std::array<std::uint16_t, kWords> words_{};
  Phase phase_ = Phase::kIdle;
  bool select_ = false;
  bool clock_ = false;
  bool output_ = true;
  bool writable_ = false; // EWEN has been given
  int bits_ = 0;          // still to come
  std::uint32_t shift_ = 0;
  int address_ = 0;
  bool every_word_ = false;
};

} // namespace vitrine::devices
