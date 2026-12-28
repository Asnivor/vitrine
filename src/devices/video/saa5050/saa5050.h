// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: b2 by Tom Seddon (github.com/tom-seddon/b2) @ 2cd8e53a8a, src/beeb/src/teletext.cpp and
//               src/beeb/include/beeb/teletext.h, GPL-3.0

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace vitrine::devices {

// The Mullard/Philips SAA5050 teletext character generator, as the BBC Micro's mode 7 drives it: a byte
// a microsecond in, six dots a half-microsecond out (12 MHz), with character rounding (the 5 x 9 font
// smoothed to 10 x 18 by its diagonal fill), the control codes (colours, graphics contiguous and
// separated, held graphics, double height, flash, conceal, background) and the chip's two-character
// pipeline.
//
// The chip draws each character's glyph row for its line of the field; the rounded font has two rows a
// line, and CRS (character rounding select, the 6845's field parity in interlace sync and video mode)
// chooses which. Without interlace the even row is drawn and doubled.
class Saa5050 {
public:
  struct Dots {
    std::uint8_t fg = 0, bg = 0;  // the colours, 0-7 (bit 0 red, 1 green, 2 blue)
    std::uint8_t bits = 0;        // six dots, bit 0 first (leftmost)
  };

  Saa5050();
  // Another chip of the family (the SAA5052 and the rest have other nations' letters), by its character generator:
  // 96 characters of ten rows, the five dots of each in bits 4 to 0, the leftmost first.
  explicit Saa5050(std::span<const std::uint8_t> characters);
  static constexpr std::size_t kCharacterBytes = 960;

  // One character, a microsecond: the byte the CRTC fetched, and whether the display was enabled.
  void byte(std::uint8_t value, bool dispen);
  // Half a microsecond of output, the row CRS selects.
  Dots emit(bool odd_row);
  // The same, both rows at once: what a tube shows of the two fields.
  struct BothRows {
    std::uint8_t fg = 0;
    std::uint8_t bg = 0;
    std::uint8_t even = 0;
    std::uint8_t odd = 0;
  };
  BothRows emit_both();

  void start_of_line();
  void end_of_line();
  void vsync();

  void sync_state(emu::StateArchive& ar);

private:
  struct Font;
  struct Output {
    std::uint8_t fg = 0, bg = 0, data0 = 0, data1 = 0;
  };
  enum Charset : std::uint8_t { kAlpha = 0, kContiguous = 1, kSeparated = 2 };

  static const Font& standard_font();

  std::shared_ptr<const Font> own_font_; // of another chip
  const Font* font_;
  std::uint8_t raster_ = 0, frame_ = 0;
  std::array<Output, 8> output_{};
  std::uint8_t write_index_ = 4, read_index_ = 0;
  std::uint8_t charset_ = 0, graphics_charset_ = 0, fg_ = 0, bg_ = 0;
  std::uint16_t last_graphics_data0_ = 0, last_graphics_data1_ = 0;
  std::uint8_t raster_shift_ = 0, raster_offset_ = 0;
  bool any_double_height_ = false, conceal_ = false, hold_ = false, text_visible_ = false,
       frame_flash_visible_ = false;
};

} // namespace vitrine::devices
