// SPDX-License-Identifier: LGPL-2.1-or-later AND GPL-3.0-or-later
// copyright-holders:Michael Zapf
// Derived from: MAME @ db241df3f0
//               src/devices/bus/ti99/internal/992board.cpp (where the text, the letters and the colours are, the
// lines'
//   times and what ends a row early)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::cores::ti992 {

// The gate array that makes the TI-99/2's picture: 32 columns by 24 rows in black and white, from the processor's own
// memory. It holds the processor while it reads a row, and lets go at the first character that means "nothing more in
// this row".
class Picture {
public:
  static constexpr int kDotsPerCycle = 2;
  static constexpr int kLineCycles = 171; // 342 dots
  static constexpr int kLines = 262;
  static constexpr int kLeft = 13;
  static constexpr int kRight = 15;
  static constexpr int kTop = 25;
  static constexpr int kBottom = 26;
  static constexpr int kTextWidth = 256;
  static constexpr int kTextLines = 192;
  static constexpr int kWidth = kLeft + kTextWidth + kRight;
  static constexpr int kHeight = kTop + kTextLines + kBottom;

  explicit Picture(std::uint8_t row_end) : row_end_(row_end) {}

  // Draws a line of the frame, which begins where its text does, and returns for how many cycles the processor is held.
  // `read` is the memory.
  template <class Read>
  int draw(int line, bool enabled, Read read) {
    constexpr std::uint16_t kText = 0xEC00;
    constexpr std::uint16_t kLetters = 0x1C00; // in the first ROM
    constexpr std::uint16_t kControl = 0xEF00;
    constexpr int kColumns = 32;
    if (line >= kHeight) {
      return enabled ? 1 : 0;
    }
    const std::uint8_t control = read(kControl);
    const bool ink = (control & 4) != 0;
    const std::uint32_t border = colour((control & 2) != 0);
    const std::uint32_t paper = colour((control & 1) != 0 ? ink : !ink);
    std::uint32_t* out = &pixels_[static_cast<std::size_t>(line) * kWidth];
    const int row = line - kTop;
    if (row < 0 || row >= kTextLines) {
      for (int dot = 0; dot < kWidth; ++dot) {
        out[dot] = border;
      }
      return enabled ? 1 : 0;
    }
    for (int dot = 0; dot < kLeft; ++dot) {
      *out++ = border;
    }
    int shown = 0;
    for (int column = 0; column < kColumns; ++column) {
      std::uint8_t dots = 0;
      if (enabled && shown == column) {
        const auto letter =
            static_cast<std::uint8_t>(read(static_cast<std::uint16_t>(kText + row / 8 * kColumns + column)) & 0x7F);
        if (letter < row_end_) {
          dots = read(static_cast<std::uint16_t>(kLetters + letter * 8 + row % 8));
          ++shown;
        }
      }
      for (int dot = 0; dot < 8; ++dot) {
        *out++ = (dots << dot & 0x80) != 0 ? colour(ink) : paper;
      }
    }
    for (int dot = 0; dot < kRight; ++dot) {
      *out++ = border;
    }
    return enabled ? shown * 8 / kDotsPerCycle + 1 : 0;
  }

  [[nodiscard]] const std::uint32_t* pixels() const { return pixels_.data(); }

private:
  static constexpr std::uint32_t colour(bool white) { return white ? 0xFFFFFFFF : 0xFF000000; }

  std::uint8_t row_end_;
  std::array<std::uint32_t, static_cast<std::size_t>(kWidth) * kHeight> pixels_{};
};

} // namespace vitrine::cores::ti992
