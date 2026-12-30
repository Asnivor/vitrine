// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (C) Curt Coder, Dirk Best
//
// Derived from: MAME @ db241df3f0
//               src/mame/epson/px8.cpp and px4.cpp (GPL-2.0-or-later): which contact each key is on.

#include "cores/shared/epson_keyboard.h"

namespace vitrine::cores {

// The rows as they are on the machine (photographs, docs/px8.md and docs/px4.md). The third legend is the number pad's,
// with Num on.
std::vector<MatrixRow> epson_keyboard_rows(bool px4) {
  constexpr auto kModifier = MatrixKey::kModifier;
  constexpr auto kAccent = MatrixKey::kAccent;
  constexpr auto kShift = MatrixKey::kShift;
  const MatrixKey num = {"Key Num", "Num", px4 ? "" : "Grph", "", 0, 7, "Right Alt", 1.5f, kShift};
  const MatrixKey last = px4 ? MatrixKey{"Key Grph", "Grph", "", "", 0, 5, "Right Ctrl", 1.0f, kShift}
                             : MatrixKey{"Key Right Ctrl", "Ctrl", "", "", 0, 5, "Right Ctrl", 1.0f, kShift};
  return {
      {{{"Key Stop", "Stop", "", "", 2, 0, "End", 1.0f, kAccent},
        {"Key Esc", "Esc", "", "", 1, 0, "Escape", 1.0f, kModifier},
        {"Key Pause", "Pause", "", "", 1, 1, "Page Down", 1.0f, kModifier},
        {"Key Help", "Help", "System", "", 1, 2, "Page Up", 1.0f, kModifier},
        {"Key PF1", "PF1", "", "", 1, 3, "Keypad 1", 1.0f, kModifier},
        {"Key PF2", "PF2", "", "", 1, 4, "Keypad 2", 1.0f, kModifier},
        {"Key PF3", "PF3", "", "", 1, 5, "Keypad 3", 1.0f, kModifier},
        {"Key PF4", "PF4", "", "", 1, 6, "Keypad 4", 1.0f, kModifier},
        {"Key PF5", "PF5", "Scrn dump", "", 1, 7, "Keypad 5", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 1.6f},
        {"Key [", "[", "{", "", 5, 6, "["},
        {"Key ]", "]", "}", "", 5, 7, "]"},
        {"Key Ins", "Ins", "Scrn", "", 0, 0, "Insert", 1.0f, kModifier},
        {"Key Del", "Del", "Clr", "", 0, 1, "Delete", 1.0f, kModifier}}},
      {{{"Key 1", "1", "!", "", 2, 1, "1"},
        {"Key 2", "2", "\"", "", 2, 2, "2"},
        {"Key 3", "3", "#", "", 2, 3, "3"},
        {"Key 4", "4", "$", "", 2, 4, "4"},
        {"Key 5", "5", "%", "", 2, 5, "5"},
        {"Key 6", "6", "&", "", 2, 6, "6"},
        {"Key 7", "7", "'", "7", 2, 7, "7"},
        {"Key 8", "8", "(", "8", 6, 0, "8"},
        {"Key 9", "9", ")", "9", 6, 1, "9"},
        {"Key 0", "0", "_", "", 6, 2, "0"},
        {"Key -", "-", "=", "-", 6, 3, "-"},
        {"Key ^", "^", "~", "", 6, 4, "="},
        {"Key Up", "↑", "", "", 6, 5, "Up", 1.6f, kAccent},
        {"Key BS", "BS", "Home", "", 6, 6, "Backspace", 1.0f, kModifier}},
       0.5f},
      {{{"Key Tab", "Tab", "", "", 6, 7, "Tab", 1.0f, kModifier},
        {"Key Q", "Q", "", "", 3, 0, "Q"},
        {"Key W", "W", "", "", 3, 1, "W"},
        {"Key E", "E", "", "", 3, 2, "E"},
        {"Key R", "R", "", "", 3, 3, "R"},
        {"Key T", "T", "", "", 3, 4, "T"},
        {"Key Y", "Y", "", "", 3, 5, "Y"},
        {"Key U", "U", "", "4", 3, 6, "U"},
        {"Key I", "I", "", "5", 3, 7, "I"},
        {"Key O", "O", "", "6", 7, 0, "O"},
        {"Key P", "P", "", "+", 7, 1, "P"},
        {"Key @", "@", "`", "", 7, 2, "`"},
        {"Key Left", "←", "", "", 7, 3, "Left", 1.0f, kAccent},
        {"Key Down", "↓", "", "", 7, 4, "Down", 1.0f, kAccent},
        {"Key Right", "→", "", "", 7, 5, "Right", 1.0f, kAccent}}},
      {{{"Key Left Ctrl", "Ctrl", "", "", 0, 2, "Left Ctrl", 1.2f, kShift},
        {"Key A", "A", "", "", 7, 6, "A"},
        {"Key S", "S", "", "", 7, 7, "S"},
        {"Key D", "D", "", "", 4, 0, "D"},
        {"Key F", "F", "", "", 4, 1, "F"},
        {"Key G", "G", "", "", 4, 2, "G"},
        {"Key H", "H", "", "", 4, 3, "H"},
        {"Key J", "J", "", "1", 4, 4, "J"},
        {"Key K", "K", "", "2", 4, 5, "K"},
        {"Key L", "L", "", "3", 4, 6, "L"},
        {"Key ;", ";", "+", "*", 4, 7, ";"},
        {"Key :", ":", "*", "/", 8, 0, "'"},
        {"Key Return", "Return", "", "", 8, 1, "Return", 1.8f, kAccent},
        {"Key Backslash", "\\", "|", "", 8, 2, "\\"}}},
      {{{"Key Left Shift", "Shift", "", "", 0, 3, "Left Shift", 1.7f, kShift},
        {"Key Z", "Z", "", "", 8, 4, "Z"},
        {"Key X", "X", "", "", 8, 5, "X"},
        {"Key C", "C", "", "", 8, 6, "C"},
        {"Key V", "V", "", "", 8, 7, "V"},
        {"Key B", "B", "", "", 5, 0, "B"},
        {"Key N", "N", "", "", 5, 1, "N"},
        {"Key M", "M", "", "0", 5, 2, "M"},
        {"Key ,", ",", "<", ",", 5, 3, ","},
        {"Key .", ".", ">", ".", 5, 4, "."},
        {"Key /", "/", "?", "", 5, 5, "/"},
        {"Key Right Shift", "Shift", "", "", 0, 6, "Right Shift", 1.7f, kShift},
        num}},
      {{{"Key Caps Lock", "Caps", "", "", 0, 4, "CapsLock", 1.0f, kModifier},
        {"Key Space", "", "", "", 8, 3, "Space", 7.6f, kModifier},
        last},
       2.2f},
  };
}

} // namespace vitrine::cores
