// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/sfc/coprocessor/sdd1/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Nintendo's S-DD1, in Star Ocean and the Super Nintendo's Street Fighter Alpha 2. It lies between the console and the
// ROM, whose upper megabytes it can exchange. It watches the console's DMA registers, and when a channel begins to read
// where the ROM has packed characters, it gives them unpacked: Golomb codes, with a guess at each bit by its
// neighbours.
class Sdd1 {
public:
  // The memory has to stay where it is.
  explicit Sdd1(std::span<const std::uint8_t> rom) : rom_(rom) { reset(); }

  void reset();
  // The console wrote to its DMA registers (4300h to 437Fh).
  void watch_dma(unsigned number, std::uint8_t value);
  [[nodiscard]] std::uint8_t read_register(unsigned number) const;
  void write_register(unsigned number, std::uint8_t value);
  // The ROM: the banks' upper halves, and everything from C0h on.
  std::uint8_t read(std::uint32_t address);
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const;

  void sync_state(emu::StateArchive& archive);

private:
  struct Channel {
    std::uint32_t address = 0;
    std::uint16_t size = 0;
  };
  // A run of bits that are as guessed, and perhaps one at its end that isn't.
  struct Run {
    std::uint8_t left = 0;
    bool miss = false;
    [[nodiscard]] bool over() const { return left == 0 && !miss; }
  };
  struct Guess {
    std::uint8_t state = 0;
    std::uint8_t bit = 0;
  };

  [[nodiscard]] std::uint8_t rom_at(std::uint32_t place) const;
  [[nodiscard]] std::uint8_t read_block(std::uint32_t address) const;

  void begin(std::uint32_t address);
  std::uint8_t code_word(unsigned length);
  void next_run(unsigned length);
  unsigned guessed_bit(unsigned context);
  unsigned next_bit();
  std::uint8_t unpack();

  std::span<const std::uint8_t> rom_;
  std::array<Channel, 8> channels_{};
  std::uint8_t chosen_ = 0; // channels
  std::uint8_t wanted_ = 0; // for one transfer
  std::array<std::uint8_t, 4> blocks_{};
  bool unpacking_ = false;

  std::uint32_t at_ = 0;
  std::uint8_t bit_at_ = 0;
  std::array<Run, 8> runs_{};
  std::array<Guess, 32> guesses_{};
  std::uint8_t planes_ = 0;   // which form the characters have
  std::uint8_t contexts_ = 0; // which neighbours count
  std::uint8_t plane_ = 0;
  std::uint8_t count_ = 0;
  std::array<std::uint16_t, 8> before_{}; // each plane's latest bits
  bool second_due_ = false;
  std::uint8_t second_ = 0; // a pair of planes comes together
};

} // namespace vitrine::devices
