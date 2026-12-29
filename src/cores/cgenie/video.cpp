// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Dirk Best
// Derived from: MAME @ db241df3f0 src/mame/eaca/cgenie.cpp (the palette and the display's character and
//               graphics rules)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
// The display of the Colour Genie, from MAME's cgenie driver (GPL-2.0-or-later, Dirk Best): the
// 16 colours of each model, the five background colours, the character ROM/font RAM selection and
// the 160 x 96 four-colour graphics layout. The drawing itself is Vitrine's: MAME's update_row is
// followed cell for cell, with the field placed in the middle of the visible 384 x 256 dots so the
// border is the machine's background colour.

#include "cores/cgenie/video.h"

#include <algorithm>
#include <cstring>

namespace vitrine::cores::cgenie {

namespace {

constexpr std::uint8_t kGraphicsModeBit = 0x20;
constexpr std::uint8_t kFontRamModeBit = 0x10;
constexpr std::uint8_t kCharacterRomModeBit = 0x08;
constexpr std::uint8_t kCursorBlinkMask = 0x03;
constexpr std::uint8_t kCursorBlink1 = 0x08;
constexpr std::uint8_t kCursorBlink2 = 0x10;

// The background colours (MAME's m_palette_bg): black, dark orange, dark green, dark grey, and the
// separately selected dark purple.
constexpr std::array<std::uint32_t, 5> kBackgrounds{0xFF000000u, 0xFF702820u, 0xFF287020u, 0xFF484848u, 0xFF700070u};

// The European palette (MAME's m_palette_eu).
constexpr std::array<std::uint32_t, 16> kPaletteEurope{
    0xFF5E5E5Eu, 0xFF11FFEAu, 0xFFFF005Eu, 0xFFEAEAEAu, 0xFFFFF900u, 0xFF6EFF00u, 0xFFFF5200u, 0xFFEAFF00u,
    0xFF0248FFu, 0xFF8ED4FFu, 0xFFFF12FFu, 0xFF8843FFu, 0xFF8C8C8Cu, 0xFF00FB8Cu, 0xFFD200FFu, 0xFFFFFFFFu};

// The New Zealand palette (MAME's m_palette_nz).
constexpr std::array<std::uint32_t, 16> kPaletteNewZealand{
    0xFFFFFFFFu, 0xFF12FFFFu, 0xFFFF6FFFu, 0xFF3177FFu, 0xFFFFCB00u, 0xFF6EFF00u, 0xFFFF5200u, 0xFF5E5E5Eu,
    0xFFEAEAEAu, 0xFF00FFDDu, 0xFFD200FFu, 0xFF0248FFu, 0xFFFFF900u, 0xFF00DA00u, 0xFFFF2200u, 0xFF000000u};

inline std::uint32_t argb(std::uint32_t rgb) { return 0xFF000000u | (rgb & 0x00FFFFFFu); }

} // namespace

std::uint32_t Video::palette_colour(int index) const {
  const auto i = static_cast<std::size_t>(index & 0x0F);
  return model_ == Model::Europe ? argb(kPaletteEurope[i]) : argb(kPaletteNewZealand[i]);
}

std::uint32_t Video::background_colour(int index) { return kBackgrounds[static_cast<std::size_t>(index % 5)]; }

void Video::render(std::span<const std::uint8_t> ram, std::span<const std::uint8_t> colour_ram,
                   std::span<const std::uint8_t> font_ram, std::span<const std::uint8_t> char_rom, std::uint8_t control,
                   const std::array<std::uint8_t, 16>& regs, std::uint64_t fields, std::uint32_t* out) const {
  const std::uint32_t back = background(control);
  std::fill_n(out, static_cast<std::size_t>(kVisibleWidth) * kVisibleHeight, back);

  const int columns = regs[1];
  const int rows = regs[6];
  if (columns <= 0 || rows <= 0) {
    return;
  }
  const int raster_lines = (regs[9] & 0x1F) + 1;
  const int start = ((regs[12] & 0x3F) << 8) | regs[13];
  const int cursor_address = ((regs[14] & 0x3F) << 8) | regs[15];
  const int cursor_start = regs[10] & 0x1F;
  const int cursor_end = regs[11] & 0x1F;
  bool cursor_blink = true;
  switch ((regs[10] >> 5) & kCursorBlinkMask) {
  case 1:
    cursor_blink = false;
    break;
  case 2:
    cursor_blink = (fields & kCursorBlink1) != 0;
    break;
  case 3:
    cursor_blink = (fields & kCursorBlink2) != 0;
    break;
  default:
    break;
  }
  const bool graphics = (control & kGraphicsModeBit) != 0;

  // The display in the middle of the 384 x 256-dot field: 4 characters of border either side and
  // (25 x 8 or 24 x 8) lines of it above and below in the text modes.
  const int width = columns * 8;
  const int height = rows * raster_lines;
  const int left = (kVisibleWidth - width) / 2;
  const int top = (kVisibleHeight - height) / 2;

  const std::uint32_t graphics_colours[4] = {back, palette_colour(8), palette_colour(6), palette_colour(5)};

  for (int row = 0; row < rows; ++row) {
    const int row_start = (start + row * columns) & 0x3FFF;
    for (int line = 0; line < raster_lines; ++line) {
      const int y = top + row * raster_lines + line;
      if (y < 0 || y >= kVisibleHeight) {
        continue;
      }
      std::uint32_t* pixel = out + static_cast<std::size_t>(y) * kVisibleWidth;
      for (int column = 0; column < columns; ++column) {
        const int cell = row_start + column;
        const auto code = cell < static_cast<int>(ram.size()) ? ram[static_cast<std::size_t>(cell)] : 0;
        const auto ink = colour_ram[static_cast<std::size_t>(cell & 0x3FF)] & 0x0F;
        const int x = left + column * 8;
        if (graphics) {
          // Four 2-bit pixels a byte, each two dots wide (160 pixels across the 40 columns).
          for (int p = 0; p < 4; ++p) {
            const auto colour = graphics_colours[(code >> (6 - 2 * p)) & 0x03];
            const int px = x + p * 2;
            if (px >= 0 && px + 1 < kVisibleWidth) {
              pixel[px] = colour;
              pixel[px + 1] = colour;
            }
          }
          continue;
        }
        std::uint8_t glyph = 0;
        const bool cursor = cursor_blink && cell == cursor_address && line >= cursor_start && line <= cursor_end;
        if (cursor) {
          glyph = 0xFF;
        } else if (code < 128 ||
                   (code < 192 && (control & kFontRamModeBit) != 0) ||
                   (code >= 192 && (control & kCharacterRomModeBit) != 0)) {
          const auto offset = static_cast<std::size_t>(code) * 8 + static_cast<std::size_t>(line);
          glyph = line < 8 && offset < char_rom.size() ? char_rom[offset] : 0;
        } else {
          const auto offset = (static_cast<std::size_t>(code) * 8 + static_cast<std::size_t>(line)) & 0x3FF;
          glyph = line < 8 ? font_ram[offset] : 0;
        }
        const std::uint32_t colour = palette_colour(ink);
        for (int bit = 0; bit < 8; ++bit) {
          const int px = x + bit;
          if (px >= 0 && px < kVisibleWidth) {
            pixel[px] = (glyph & (0x80 >> bit)) != 0 ? colour : back;
          }
        }
      }
    }
  }
}

} // namespace vitrine::cores::cgenie
