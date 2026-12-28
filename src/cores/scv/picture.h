// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/epoch/scv.cpp (the picture), copyright-holders Wilbert Pol

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::scv {

// Epoch's TV-1: 32 by 16 characters, or blocks of colour, of which 24 by 14 and a little are shown, and 128 sprites of
// 16 by 16 dots, all in 5K of memory that the processor has on its bus.
//
//   0000h  128 patterns, 32 bytes each: a byte is four dots of one line and of the next
//   1000h  the characters, or blocks
//   1200h  the sprites, four bytes each
//   1400h  four registers
class Picture {
public:
  static constexpr std::size_t kMemorySize = 0x1404;
  static constexpr std::size_t kCharacterRomSize = 0x400;

  static constexpr int kDotsPerLine = 456;
  static constexpr int kWidth = 192;
  static constexpr int kHeight = 222;
  static constexpr int kFirstLine = 23;
  // From here on the processor may change everything for the next picture, though five lines are still to come: they
  // are drawn with this one.
  static constexpr int kInterruptLine = 240;

  Picture();

  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }
  [[nodiscard]] std::span<const std::uint8_t> memory() const { return memory_; }
  [[nodiscard]] std::span<std::uint8_t> character_rom() { return characters_; }

  // The television's line `line` begins, 0 to 261 or 293.
  void begin_line(int line);

  [[nodiscard]] const std::uint32_t* pixels() const { return pixels_.data(); }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kFirstDot = 24;
  static constexpr std::size_t kCharacters = 0x1000;
  static constexpr std::size_t kSprites = 0x1200;
  static constexpr std::size_t kRegisters = 0x1400;

  using Line = std::array<std::uint8_t, 256 + 16>;

  void draw_line(int line);
  void draw_background(int line, Line& dots) const;
  void draw_sprites(int line, Line& dots) const;
  // A pattern, or the rows and halves of it that are wanted.
  struct Shape {
    std::uint8_t x;
    std::uint8_t y;
    std::uint8_t pattern;
    std::uint8_t colour;
    int first_row;
    int end_row;
    bool left;
    bool right;
  };
  void draw_shape(int line, const Shape& shape, Line& dots) const;

  std::array<std::uint8_t, kMemorySize> memory_{};
  std::array<std::uint8_t, kCharacterRomSize> characters_{};
  std::vector<std::uint32_t> pixels_;
};

} // namespace vitrine::cores::scv
