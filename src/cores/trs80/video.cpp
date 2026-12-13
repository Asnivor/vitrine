// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Juergen Buchmueller, Robbbert
// Derived from: MAME src/mame/trs/trs80_v.cpp and trs80m3_v.cpp (the cell sizes, block graphics and
//               the Model I's dropped descenders)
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

} // namespace vitrine::cores::trs80