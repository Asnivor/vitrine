// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: b2 by Tom Seddon (github.com/tom-seddon/b2) @ 2cd8e53a8a, src/beeb/src/VideoULA.cpp and
//               src/beeb/include/beeb/VideoULA.h, GPL-3.0

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::cores::bbc {

// The cursor's width, from the Video ULA's control bits: a pattern of half-microsecond units (b2's).
constexpr std::uint8_t cursor_pattern(int index) {
  std::uint8_t r = 0;
  if ((index & 1) != 0) {
    r |= 3 << 4 | 3 << 6;
  }
  if ((index & 2) != 0) {
    r |= 3 << 2;
  }
  if ((index & 4) != 0) {
    r |= 3 << 0;
  }
  return r;
}

// The BBC Micro's Video ULA (&FE20 control, &FE21 palette): takes each byte the 6845 fetches, shifts it
// out as 1, 2, 4 or 8 pixels at 2, 4, 8 or 16 MHz through the 16-entry palette (logical to physical
// colour, with the flash bit), and draws the cursor the 6845 marks. Mode 7 takes its pixels from the
// SAA5050 instead; the ULA's teletext bit says which.
class VideoUla {
public:
  // the control register's bits
  [[nodiscard]] bool flash() const { return (control_ & 0x01) != 0; }
  [[nodiscard]] bool teletext() const { return (control_ & 0x02) != 0; }
  [[nodiscard]] int line_width() const { return (control_ >> 2) & 3; }  // 0-3: 2, 4, 8, 16 MHz pixels
  [[nodiscard]] bool fast_6845() const { return (control_ & 0x10) != 0; }
  [[nodiscard]] int cursor() const { return (control_ >> 5) & 7; }
  [[nodiscard]] std::uint8_t control() const { return control_; }

  void write_control(std::uint8_t value) { control_ = value; }
  void write_palette(std::uint8_t value) {
    palette_[static_cast<std::size_t>(value >> 4)] = static_cast<std::uint8_t>((value & 0x0F) ^ 7);
  }

  // A 6845 fetch: the byte and its cursor signal.
  void byte(std::uint8_t value, bool cudisp) {
    work_ = value;
    if (cudisp) {
      cursor_pattern_ = kCursorPatterns[static_cast<std::size_t>(cursor())];
    }
  }

  // Half a microsecond: eight pixels at 16 MHz, ARGB; `display`: the 6845's display enable (else border).
  void emit(std::uint32_t* out, bool display);
  // In mode 7: the teletext's eight pixels take the cursor (inverted where it is).
  void teletext_cursor(std::uint32_t* out);

  // The colour of physical colour 0-7 (bit 0 red, 1 green, 2 blue).
  static std::uint32_t argb(int physical) {
    return 0xFF000000u | ((physical & 1) != 0 ? 0xFF0000u : 0u) | ((physical & 2) != 0 ? 0x00FF00u : 0u) |
           ((physical & 4) != 0 ? 0x0000FFu : 0u);
  }

  void reset() {
    control_ = 0;
    palette_ = {};
    work_ = 0;
    cursor_pattern_ = 0;
  }

  void sync_state(emu::StateArchive& ar);

private:
  static constexpr std::array<std::uint8_t, 8> kCursorPatterns = {cursor_pattern(0), cursor_pattern(1), cursor_pattern(2),
                                                                  cursor_pattern(3), cursor_pattern(4), cursor_pattern(5),
                                                                  cursor_pattern(6), cursor_pattern(7)};

  std::uint32_t shift() {
    const int index = ((work_ >> 1) & 1) | ((work_ >> 2) & 2) | ((work_ >> 3) & 4) | ((work_ >> 4) & 8);
    work_ = static_cast<std::uint8_t>((work_ << 1) | 1);
    int phys = palette_[static_cast<std::size_t>(index)];
    if ((phys & 8) != 0 && flash()) {
      phys ^= 7;
    }
    return argb(phys & 7);
  }

  std::uint8_t control_ = 0;
  std::array<std::uint8_t, 16> palette_{};
  std::uint8_t work_ = 0;
  std::uint8_t cursor_pattern_ = 0;
};

} // namespace vitrine::cores::bbc
