// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Juergen Buchmueller, Robbbert
// Derived from: MAME @ db241df3f0 src/mame/trs/trs80_v.cpp and trs80m3_v.cpp (the cell sizes, block graphics and
//               the Model I's dropped descenders), and meritum.cpp (the Meritum's characters)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
// The display, from MAME's trs80_v.cpp and trs80m3_v.cpp (BSD-3-Clause, Juergen Buchmueller and
// Robbbert): the same cell sizes, block graphics and the Model I's dropped descenders.

#include "cores/trs80/video.h"

namespace vitrine::cores::trs80 {

namespace {

constexpr std::uint32_t kWhite = 0xFFFFFFFF;

// The Model I's descenders (g, j, p, q, y and the comma and semicolon) start two rows down.
bool has_descender(std::uint8_t code) {
  return code == 0x2C || code == 0x3B || code == 0x67 || code == 0x6A || code == 0x70 || code == 0x71 ||
         code == 0x79;
}

// Where a line of a character is in the Meritum's ROM, sixteen lines to each.
std::size_t meritum_glyph(std::uint8_t code, int line, bool small) {
  const auto at = static_cast<std::size_t>(line);
  if (!small) {
    return static_cast<std::size_t>(code) << 4 | at;
  }
  // MAME's guess: the comma and the semicolon hang below the line, as the TRS-80's circuit has them.
  constexpr std::size_t kComma = 0x2BE;
  constexpr std::size_t kSemicolon = 0x3AF;
  const int glyph = code & 0xBF;
  if (glyph == ',' && line >= 2) {
    return kComma + at;
  }
  if (glyph == ';' && line >= 1) {
    return kSemicolon + at;
  }
  const std::size_t address = static_cast<std::size_t>(glyph) << 4 | at;
  return (address & 0x800) >> 1 | (address & 0x3FF);
}

} // namespace

Video::Video(Machine machine, std::span<const std::uint8_t> chargen) : machine_(machine), chargen_(chargen) {}

void Video::render(const std::uint8_t* video_ram, bool wide, bool seven_bit, std::uint32_t* out) const {
  const int columns = wide ? 32 : 64;
  const int cell_width = machine_ == Machine::ModelI ? 6 : 8;
  const int stride = wide ? 2 : 1;
  const int width = columns * cell_width;
  for (int row = 0; row < 16; ++row) {
    for (int line = 0; line < 12; ++line) {
      std::uint32_t* pixel = out + static_cast<std::ptrdiff_t>(row * 12 + line) * width;
      for (int column = 0; column < columns; ++column) {
        std::uint8_t code = video_ram[row * 64 + column * stride];
        if ((code & 0x80) != 0) {
          // 2 x 3 blocks on the Model I, 2 x 2 on the Model III; each band is four scanlines.
          if (machine_ == Machine::ModelI) {
            const int first = (line & 0x0C) >> 1;
            for (int i = 0; i < 3; ++i) {
              *pixel++ = (code & (1u << first)) != 0 ? kWhite : 0;
            }
            for (int i = 0; i < 3; ++i) {
              *pixel++ = (code & (1u << (first + 1))) != 0 ? kWhite : 0;
            }
          } else {
            const int first = (line & 0x0C) >> 1;
            for (int i = 0; i < 4; ++i) {
              *pixel++ = (code & (1u << first)) != 0 ? kWhite : 0;
            }
            for (int i = 0; i < 4; ++i) {
              *pixel++ = (code & (1u << (first + 1))) != 0 ? kWhite : 0;
            }
          }
          continue;
        }
        if (seven_bit && code < 32) {
          code = static_cast<std::uint8_t>(code + 64);
        }
        std::uint8_t glyph = 0;
        if (machine_ == Machine::ModelI) {
          if (has_descender(code)) {
            if (line >= 2 && line < 10) {
              glyph = chargen_[static_cast<std::size_t>(code) * 8 + static_cast<std::size_t>(line - 2)];
            }
          } else if (line < 8) {
            glyph = chargen_[static_cast<std::size_t>(code) * 8 + static_cast<std::size_t>(line)];
          }
          for (int bit = 5; bit >= 0; --bit) {
            *pixel++ = (glyph & (1u << bit)) != 0 ? kWhite : 0;
          }
        } else {
          if (line < 8) {
            glyph = chargen_[static_cast<std::size_t>(code & 0x7F) * 8 + static_cast<std::size_t>(line)];
          }
          for (int bit = 7; bit >= 0; --bit) {
            *pixel++ = (glyph & (1u << bit)) != 0 ? kWhite : 0;
          }
        }
      }
    }
  }
}

// From MAME's meritum.cpp, screen_update_meritum1 and screen_update_meritum2. The Meritum I's ROM is half the size of
// the II's: address line 10 isn't there, and bit 6 of the code is ignored; the comma and the semicolon come from
// elsewhere.
void Video::render_meritum(const std::uint8_t* video_ram, bool wide, std::uint32_t* out) const {
  constexpr std::size_t kSmallRom = 0x800;
  const bool small = chargen_.size() <= kSmallRom;
  const int columns = wide ? 32 : 64;
  const int stride = wide ? 2 : 1;
  for (int row = 0; row < 16; ++row) {
    for (int line = 0; line < 12; ++line) {
      for (int column = 0; column < columns; ++column) {
        const std::uint8_t code = video_ram[row * 64 + column * stride];
        const auto glyph = static_cast<std::uint8_t>(~chargen_[meritum_glyph(code, line, small)]);
        for (int bit = 5; bit >= 0; --bit) {
          *out++ = (glyph & (1u << bit)) != 0 ? kWhite : 0;
        }
      }
    }
  }
}

// From MAME's trs80_v.cpp, screen_update_sys80 and screen_update_ht1080z.
void Video::render_genie(const std::uint8_t* video_ram, const GenieView& view, std::uint32_t* out) const {
  constexpr std::size_t kTallCharacterRom = 0x800;
  const bool tall = chargen_.size() == kTallCharacterRom;
  const int columns = view.cut ? 32 : 64;
  const int first_column = view.cut && view.right_half ? 32 : 0;
  for (int row = 0; row < 16; ++row) {
    for (int line = 0; line < 12; ++line) {
      const int band = (line & 0x0C) >> 1;
      for (int column = 0; column < columns; ++column) {
        std::uint8_t code = video_ram[row * 64 + first_column + column];
        std::uint8_t dots = 0;  // six, from bit 5 down
        if ((code & 0x80) != 0) {
          dots = static_cast<std::uint8_t>(((code >> band) & 1) * 0x38 | ((code >> (band + 1)) & 1) * 0x07);
        } else {
          if (view.capitals_only) {
            code = static_cast<std::uint8_t>(code & 0x3F);
          }
          if (code < 0x20) {
            code = static_cast<std::uint8_t>(code + 0x40);
          }
          const int glyph_line = !tall && has_descender(code) ? line - 2 : line;
          if (tall) {
            dots = static_cast<std::uint8_t>(chargen_[static_cast<std::size_t>(code * 16 + line)] >> 2);
          } else if (glyph_line >= 0 && glyph_line < 8) {
            dots = chargen_[static_cast<std::size_t>(code * 8 + glyph_line)];
          }
        }
        for (int bit = 5; bit >= 0; --bit) {
          *out++ = (dots & (1 << bit)) != 0 ? kWhite : 0;
        }
      }
    }
  }
}

// From MAME's trs80m3_v.cpp, screen_update_trs80m3.
void Video::render_model4(const std::uint8_t* video_ram, const Mode& mode, std::uint32_t* out) const {
  constexpr int kVideoRamMask = 0x7FF;
  const int columns = mode.eighty ? 80 : 64;
  const int rows = mode.eighty ? 24 : 16;
  const int lines = mode.eighty ? 10 : 12;
  const int step = mode.wide ? 2 : 1;
  for (int row = 0; row < rows; ++row) {
    for (int line = 0; line < lines; ++line) {
      for (int column = 0; column < columns; column += step) {
        const std::uint8_t code = video_ram[(mode.start + row * columns + column) & kVideoRamMask];
        std::uint8_t dots = 0;
        if ((code & 0x80) != 0 && !mode.inverse && (code & 0x40) == 0) {
          const int band = (line & 0x0C) >> 1;  // two blocks across, a band of them every four lines
          dots = static_cast<std::uint8_t>(((code >> band) & 1) * 0xF0 | ((code >> (band + 1)) & 1) * 0x0F);
        } else {
          int glyph = code;
          if (mode.inverse) {
            glyph &= 0x7F;
          } else if ((code & 0x80) != 0 && mode.alternate) {
            glyph &= 0xBF;
          }
          if (line < 8) {
            dots = chargen_[static_cast<std::size_t>(glyph * 8 + line)];
          }
          if (mode.inverse && (code & 0x80) != 0) {
            dots = static_cast<std::uint8_t>(~dots);
          }
        }
        for (int bit = 7; bit >= 0; --bit) {
          *out++ = (dots & (1 << bit)) != 0 ? kWhite : 0;
        }
      }
    }
  }
}

} // namespace vitrine::cores::trs80
