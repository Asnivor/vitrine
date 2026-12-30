// SPDX-License-Identifier: LGPL-2.1-or-later AND GPL-3.0-or-later
// copyright-holders:Michael Zapf
// Derived from: MAME @ db241df3f0
//               src/devices/bus/ti99/internal/992board.cpp (the contacts of the keys and what they say)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/ti992/keyboard.h"

namespace vitrine::cores::ti992 {

const std::vector<MatrixRow>& keyboard_rows() {
  constexpr auto kModifier = MatrixKey::kModifier;
  constexpr auto kShift = MatrixKey::kShift;
  static const std::vector<MatrixRow> kRows = {
      {{{"Key 1", "1", "!", "DEL", 0, 7, "1"},
        {"Key 2", "2", "@", "INS", 0, 6, "2"},
        {"Key 3", "3", "#", "ERASE", 0, 5, "3"},
        {"Key 4", "4", "$", "CLEAR", 0, 4, "4"},
        {"Key 5", "5", "%", "BEGIN", 0, 3, "5"},
        {"Key 6", "6", "^", "PROC'D", 0, 2, "6"},
        {"Key 7", "7", "&", "AID", 0, 1, "7"},
        {"Key 8", "8", "*", "REDO", 0, 0, "8"},
        {"Key 9", "9", "(", "BACK", 1, 0, "9"},
        {"Key 0", "0", ")", "", 2, 0, "0"},
        {"Key =", "=", "+", "QUIT", 3, 0, "="}},
       0.0f},
      {{{"Key Q", "Q", "", "", 1, 7, "Q"},
        {"Key W", "W", "", "~", 1, 6, "W"},
        {"Key E", "E", "", "↑", 1, 5, "E"},
        {"Key R", "R", "", "[", 1, 4, "R"},
        {"Key T", "T", "", "]", 1, 3, "T"},
        {"Key Y", "Y", "", "", 1, 2, "Y"},
        {"Key U", "U", "", "_", 2, 2, "U"},
        {"Key I", "I", "", "?", 1, 1, "I"},
        {"Key O", "O", "", "'", 2, 1, "O"},
        {"Key P", "P", "", "\"", 3, 1, "P"},
        {"Key /", "/", "-", "", 4, 0, "/"}},
       0.5f},
      {{{"Key A", "A", "", "|", 2, 7, "A"},
        {"Key S", "S", "", "←", 2, 6, "S"},
        {"Key D", "D", "", "→", 2, 5, "D"},
        {"Key F", "F", "", "{", 2, 4, "F"},
        {"Key G", "G", "", "}", 3, 4, "G"},
        {"Key H", "H", "", "", 2, 3, "H"},
        {"Key J", "J", "", "", 3, 3, "J"},
        {"Key K", "K", "", "", 3, 2, "K"},
        {"Key L", "L", "", "", 4, 2, "L"},
        {"Key ;", ";", ":", "", 4, 1, ";"},
        {"Key Enter", "ENTER", "", "", 5, 0, "Return", 1.0f, kModifier}},
       0.75f},
      {{{"Key Shift", "SHIFT", "", "", 4, 7, "Left Shift", 1.0f, kShift},
        {"Key Z", "Z", "", "\\", 3, 7, "Z"},
        {"Key X", "X", "", "↓", 3, 6, "X"},
        {"Key C", "C", "", "`", 3, 5, "C"},
        {"Key V", "V", "", "", 4, 5, "V"},
        {"Key B", "B", "", "", 5, 5, "B"},
        {"Key N", "N", "", "", 4, 4, "N"},
        {"Key M", "M", "", "", 5, 4, "M"},
        {"Key ,", ",", "<", "", 4, 3, ","},
        {"Key .", ".", ">", "", 5, 3, "."},
        {"Key Right Shift", "SHIFT", "", "", 5, 1, "Right Shift", 1.0f, kShift}},
       0.25f},
      {{{"Key CTRL", "CTRL", "", "", 4, 6, "Left Ctrl, Right Ctrl", 1.0f, kShift},
        {"Key Space", "", "", "", 5, 6, "Space", 6.0f},
        {"Key FCTN", "FCTN", "", "", 5, 2, "Left Alt, Right Alt", 1.0f, kShift},
        {"Key Break", "BREAK", "", "", 5, 7, "Backspace", 1.0f, kModifier}},
       1.0f},
  };
  return kRows;
}

} // namespace vitrine::cores::ti992
