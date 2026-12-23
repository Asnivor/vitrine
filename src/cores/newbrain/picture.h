// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::newbrain {

// The NewBrain's picture, made by a counter and a handful of TTL chips from a list of characters in RAM. Nothing tells
// it how long a line is: a zero ends a row of text, two zeros end the picture, and three begin the graphics, which then
// fill the rest of it, one byte after another. While it reads, the processor waits.
class Picture {
public:
  static constexpr int kDots = 640;
  static constexpr int kLines = 250;
  static constexpr std::size_t kCharacterRomSize = 0x1000;

  // The bits of the mode register, port &0C.
  enum Mode : std::uint8_t {
    kReversed = 0x01,
    kFullSet = 0x02, // 256 characters; clear: 128, and again reversed
    kNarrow = 0x04,  // graphics of 256 or 512 dots
    kShort = 0x08,   // characters of 8 lines; clear: of 10
    kWide = 0x40,    // 80 columns; clear: 40
  };

  explicit Picture(std::span<const std::uint8_t> character_rom) : character_rom_(character_rom) {}

  // The top of the picture: the counter takes the address that was written last.
  void begin(std::uint16_t address);
  // Draws the next line and returns how many bytes it read for it.
  int draw_line(std::span<const std::uint8_t> ram, std::uint8_t mode, std::span<std::uint32_t, kDots> out);

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] std::uint8_t character_dots(std::uint8_t character, std::uint8_t mode) const;

  std::span<const std::uint8_t> character_rom_;
  std::uint16_t row_address_ = 0;
  std::uint16_t address_ = 0;
  int row_line_ = 0;
  // Whether each of the last three bytes was something else than a zero.
  bool last_ = true;
  bool before_last_ = true;
  bool text_ = true; // the third of them, which holds until the line's end
};

} // namespace vitrine::cores::newbrain
