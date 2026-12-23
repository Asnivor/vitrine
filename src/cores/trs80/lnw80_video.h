// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::trs80 {

// The LNW80's picture: 480 x 192 dots in every mode, drawn from the 1K of text RAM and the 16K of six-bit graphics RAM.
// Its register is port &FE: bit 0 reverses the picture (the two modes without colour), bits 1 and 2 the mode, and
// bit 3, which the machine acts on, puts the graphics RAM in the CPU's first 16K.
class Lnw80Video {
public:
  static constexpr int kWidth = 80 * 6;
  static constexpr int kHeight = 16 * 12;
  static constexpr std::size_t kGraphicsBytes = 0x4000;
  static constexpr std::uint8_t kInverse = 0x01, kHires = 0x02, kColour = 0x04, kGraphicsRamIn = 0x08;

  explicit Lnw80Video(std::span<const std::uint8_t> chargen) : chargen_(chargen) {}

  // Draws the screen; `wide` is the 32-character mode (port &FF bit 3).
  void render(std::span<const std::uint8_t> video_ram, std::span<const std::uint8_t> graphics, std::uint8_t mode,
              bool wide, std::uint32_t* out) const;

  // Where the graphics RAM holds the six dots of a cell's scan line (columns 64-79 are in its last quarter).
  [[nodiscard]] static constexpr std::size_t graphics_address(int row, int line, int column) {
    constexpr int kTextColumns = 64;
    return static_cast<std::size_t>(column < kTextColumns ? line << 10 | row << 6 | column
                                                          : 0x3000 | (line & 3) << 10 | row << 6 | (line >> 2) << 4 |
                                                                (column - kTextColumns));
  }

private:
  using Line = std::array<bool, static_cast<std::size_t>(kWidth)>;
  // One scan line of the text and block graphics, 64 cells or 32 of twice the width.
  void text_line(std::span<const std::uint8_t> video_ram, int row, int line, bool wide, Line& dots) const;

  std::span<const std::uint8_t> chargen_;
};

} // namespace vitrine::cores::trs80
