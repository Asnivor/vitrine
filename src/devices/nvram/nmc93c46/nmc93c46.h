// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// National Semiconductor's NMC93C46, 64 words of 16 bits of electrically erasable memory on a three-wire serial line
// ("NMC93C06/C46" data sheet). With the chip selected, each rising edge of the clock takes a bit: a one to start, two
// of opcode and six of address, from the highest, and for a write sixteen of data. A read gives a zero, then the word,
// and goes on to the next one for as long as it is clocked. Writing starts when the chip is deselected; here it is over
// at once, so the ready line that follows is always high.
//
// The chips with an ORG pin (93LC46A and B, for one) can be wired as 128 bytes instead: an address has seven bits then,
// and the data eight. The larger ones of the family, up to 1024 words, speak the same with longer addresses; the 93C56
// and the 93C76 have the address length of the next size, and don't look at the highest bit.
class Nmc93c46 {
public:
  static constexpr std::size_t kWords = 64;
  static constexpr std::size_t kMostWords = 1024; // of the 93C86
  enum class Organisation : std::uint8_t { kWords, kBytes };
  enum class Kind : std::uint8_t { k93C46, k93C56, k93C66, k93C76, k93C86 };
  // How many words of 16 bits a kind holds.
  [[nodiscard]] static constexpr std::size_t words_of(Kind kind) {
    return kind == Kind::k93C46 ? kWords : kWords << static_cast<unsigned>(kind);
  }

  Nmc93c46() : Nmc93c46(Organisation::kWords) {}
  explicit Nmc93c46(Organisation organisation, Kind kind = Kind::k93C46)
      : count_(words_of(kind)),
        address_bits_((kind == Kind::k93C46 ? 6 : kind <= Kind::k93C66 ? 8 : 10) +
                      (organisation == Organisation::kBytes ? 1 : 0)),
        cell_bits_(organisation == Organisation::kBytes ? 8 : 16) {
    words_.fill(0xFFFF);
  }

  void set_lines(bool select, bool clock, bool data);
  [[nodiscard]] bool output() const { return output_; }

  // What it keeps with the power off. Of two bytes, the first is a word's upper half.
  [[nodiscard]] std::span<const std::uint16_t> words() const { return std::span(words_).first(count_); }
  void set_words(std::span<const std::uint16_t> words) {
    std::ranges::copy(words.first(std::min(words.size(), count_)), words_.begin());
  }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Phase : std::uint8_t { kIdle, kCommand, kReading, kWriting, kWritten };

  void take_bit(bool data);
  void run_command();
  void commit();
  [[nodiscard]] std::uint32_t read_cell() const;
  void write_cell(std::uint32_t value);

  std::size_t count_;
  int address_bits_;
  int cell_bits_;
  std::array<std::uint16_t, kMostWords> words_{};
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
