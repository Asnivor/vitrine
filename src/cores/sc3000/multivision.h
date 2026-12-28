// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/sega/sg1000.cpp (the keys' and the sticks' lines), copyright-holders Curt
// Coder

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <cstdint>
#include <vector>

namespace vitrine::cores::sc3000 {

// What Tsukuda's Othello Multivision has in place of the SG-1000's controllers: keys on the case for the board's
// columns and rows, a stick with two buttons beside them and, on the FG-2000, a socket for a second player's.
// The first four of its ports are these keys' lines.
[[nodiscard]] inline std::vector<MatrixRow> multivision_keys() {
  return {{{{"Key 1", "1", "", "", 0, 0, "1"},
            {"Key 2", "2", "", "", 0, 1, "2"},
            {"Key 3", "3", "", "", 0, 2, "3"},
            {"Key 4", "4", "", "", 0, 3, "4"},
            {"Key 5", "5", "", "", 0, 4, "5"},
            {"Key 6", "6", "", "", 0, 5, "6"},
            {"Key 7", "7", "", "", 1, 0, "7"},
            {"Key 8", "8", "", "", 1, 1, "8"},
            {"Key 9", "9", "#", "", 1, 2, "9"},
            {"Key 0", "0", "*", "", 1, 3, "0"}}},
          {{{"Key A", "A", "", "", 2, 0, "A"},
            {"Key B", "B", "", "", 2, 1, "B"},
            {"Key C", "C", "", "", 2, 2, "C"},
            {"Key D", "D", "", "", 2, 3, "D"},
            {"Key E", "E", "", "", 2, 4, "E"},
            {"Key F", "F", "", "", 2, 5, "F"},
            {"Key G", "G", "", "", 3, 0, "G"},
            {"Key H", "H", "", "", 3, 1, "H"}},
           1.0f}};
}

// A port of C0h to FFh: the keys, or the sticks, whose six lines each are one byte and a half, low for what is held.
[[nodiscard]] inline std::uint8_t multivision_port(const MatrixKeyboard& keys, std::uint8_t first, std::uint8_t second,
                                                   std::uint8_t port) {
  constexpr unsigned kSticks = 4;
  if ((port & kSticks) == 0) {
    return static_cast<std::uint8_t>(~keys.line(port & 3u));
  }
  return static_cast<std::uint8_t>((port & 1) != 0 ? 0xF0 | (second >> 2) : (first & 0x3F) | (second << 6));
}

} // namespace vitrine::cores::sc3000
