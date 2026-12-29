// SPDX-License-Identifier: LGPL-2.1-or-later AND GPL-3.0-or-later
// copyright-holders:Michael Zapf
// Derived from: MAME @ db241df3f0 src/mame/ti/ti99_8.cpp (the contacts of the keys)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/ti998/keyboard.h"

namespace vitrine::cores::ti998 {

const std::vector<MatrixRow>& keyboard_rows() {
  constexpr auto kModifier = MatrixKey::kModifier;
  constexpr auto kShift = MatrixKey::kShift;
  static const std::vector<MatrixRow> kRows = {
      {{{"Key 1", "1", "!", "DEL", 1, 4, "1"},
        {"Key 2", "2", "@", "INS", 2, 4, "2"},
        {"Key 3", "3", "#", "ERASE", 3, 4, "3"},
        {"Key 4", "4", "$", "CLEAR", 4, 4, "4"},
        {"Key 5", "5", "%", "BEGIN", 5, 4, "5"},
        {"Key 6", "6", "^", "PROC'D", 6, 4, "6"},
        {"Key 7", "7", "&", "AID", 7, 4, "7"},
        {"Key 8", "8", "*", "REDO", 8, 4, "8"},
        {"Key 9", "9", "(", "BACK", 9, 4, "9"},
        {"Key 0", "0", ")", "", 10, 4, "0"},
        {"Key =", "=", "+", "QUIT", 11, 4, "="},
        {"Key -", "-", "_", "", 12, 4, "-"},
        {"Key `", "`", "~", "", 13, 3, "`"}},
       0.0f},
      {{{"Key Q", "Q", "", "", 1, 3, "Q"},
        {"Key W", "W", "", "", 2, 3, "W"},
        {"Key E", "E", "", "↑", 3, 3, "E"},
        {"Key R", "R", "", "", 4, 3, "R"},
        {"Key T", "T", "", "", 5, 3, "T"},
        {"Key Y", "Y", "", "", 6, 3, "Y"},
        {"Key U", "U", "", "", 7, 3, "U"},
        {"Key I", "I", "", "", 8, 3, "I"},
        {"Key O", "O", "", "", 9, 3, "O"},
        {"Key P", "P", "", "", 10, 3, "P"},
        {"Key [", "[", "{", "", 11, 3, "["},
        {"Key ]", "]", "}", "", 12, 3, "]"},
        {"Key \\", "\\", "|", "", 13, 4, "\\"}},
       0.5f},
      {{{"Key Alpha Lock", "ALPHA LOCK", "", "", 0, 4, "CapsLock", 1.4f, kShift},
        {"Key A", "A", "", "", 1, 2, "A"},
        {"Key S", "S", "", "←", 2, 2, "S"},
        {"Key D", "D", "", "→", 3, 2, "D"},
        {"Key F", "F", "", "", 4, 2, "F"},
        {"Key G", "G", "", "", 5, 2, "G"},
        {"Key H", "H", "", "", 6, 2, "H"},
        {"Key J", "J", "", "", 7, 2, "J"},
        {"Key K", "K", "", "", 8, 2, "K"},
        {"Key L", "L", "", "", 9, 2, "L"},
        {"Key ;", ";", ":", "", 10, 2, ";"},
        {"Key '", "'", "\"", "", 11, 2, "'"},
        {"Key Enter", "ENTER", "", "", 12, 2, "Return", 1.6f, kModifier}},
       0.0f},
      {{{"Key Shift", "SHIFT", "", "", 0, 1, "Left Shift", 1.7f, kShift},
        {"Key Z", "Z", "", "", 1, 1, "Z"},
        {"Key X", "X", "", "↓", 2, 1, "X"},
        {"Key C", "C", "", "", 3, 1, "C"},
        {"Key V", "V", "", "", 4, 1, "V"},
        {"Key B", "B", "", "", 5, 1, "B"},
        {"Key N", "N", "", "", 6, 1, "N"},
        {"Key M", "M", "", "", 7, 1, "M"},
        {"Key ,", ",", "<", "", 8, 1, ","},
        {"Key .", ".", ">", "", 9, 1, "."},
        {"Key /", "/", "?", "", 10, 1, "/"},
        {"Key Right Shift", "SHIFT", "", "", 11, 1, "Right Shift", 1.7f, kShift}},
       0.0f},
      {{{"Key CTRL", "CTRL", "", "", 0, 2, "Left Ctrl, Right Ctrl", 1.5f, kShift},
        {"Key Space", "", "", "", 12, 1, "Space", 8.0f},
        {"Key FCTN", "FCTN", "", "", 0, 3, "Left Alt, Right Alt", 1.5f, kShift}},
       1.0f},
  };
  return kRows;
}

} // namespace vitrine::cores::ti998
