// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The contacts are documented by MAME's driver (src/mame/transam/triton.cpp, BSD-3-Clause, Nigel Barnes). The keyboard is
// GRI's model 756; the four buttons above it are on the computer's panel, on the ninth line here.

#include "cores/triton/keyboard.h"

namespace vitrine::cores::triton {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;

} // namespace

const std::vector<MatrixRow>& keyboard_rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key Clear Screen", "CLEAR SCREEN", "", "", 8, 3, "Home", 1.6f, kAccent},
        {"Key Initialise", "INITIALISE", "", "", 8, 4, "Insert", 1.6f, kAccent},
        {"Key Menu", "MENU", "", "", 8, 5, "End", 1.6f, kAccent},
        {"Key Pause", "PAUSE", "", "", 8, 6, "Page Down", 1.6f, MatrixKey::kAccent | MatrixKey::kSticky}},
       0.2f},
      {{{"Key Esc", "ESC", "", "", 2, 7, "Escape", 1.0f, kModifier},
        {"Key 1", "1", "!", "", 4, 10, "1"},
        {"Key 2", "2", "\"", "", 4, 9, "2"},
        {"Key 3", "3", "#", "", 4, 8, "3"},
        {"Key 4", "4", "$", "", 4, 7, "4"},
        {"Key 5", "5", "%", "", 4, 6, "5"},
        {"Key 6", "6", "&", "", 4, 5, "6"},
        {"Key 7", "7", "'", "", 4, 4, "7"},
        {"Key 8", "8", "(", "", 4, 3, "8"},
        {"Key 9", "9", ")", "", 4, 2, "9"},
        {"Key 0", "0", "", "", 4, 1, "0"},
        {"Key -", "-", "=", "", 4, 0, "-"},
        {"Key ~", "~", "^", "", 2, 4, "="},
        {"Key |", "|", "\\", "", 2, 3, "`"},
        {"Key Delete", "DEL", "", "", 3, 3, "Backspace, Delete", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key Keypad 7", "7", "", "", 2, 2, "Keypad 7"},
        {"Key Keypad 8", "8", "", "", 2, 1, "Keypad 8"},
        {"Key Keypad 9", "9", "", "", 2, 0, "Keypad 9"}},
       0.0f},
      {{{"Key Q", "Q", "", "", 5, 10, "Q"},
        {"Key W", "W", "", "", 5, 9, "W"},
        {"Key E", "E", "", "", 5, 8, "E"},
        {"Key R", "R", "", "", 5, 7, "R"},
        {"Key T", "T", "", "", 5, 6, "T"},
        {"Key Y", "Y", "", "", 5, 5, "Y"},
        {"Key U", "U", "", "", 5, 4, "U"},
        {"Key I", "I", "", "", 5, 3, "I"},
        {"Key O", "O", "", "", 5, 2, "O"},
        {"Key P", "P", "", "", 5, 1, "P"},
        {"Key \\", "\\", "@", "", 5, 0, "\\"},
        {"Key [", "[", "{", "", 1, 4, "["},
        {"Key ]", "]", "}", "", 1, 3, "]"},
        {"Key Enter", "RETURN", "", "", 3, 8, "Return", 1.5f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key Keypad 4", "4", "", "", 1, 2, "Keypad 4"},
        {"Key Keypad 5", "5", "", "", 1, 1, "Keypad 5"},
        {"Key Keypad 6", "6", "", "", 1, 0, "Keypad 6"}},
       0.5f},
      {{{"Key Ctrl", "CTRL", "", "", 8, 1, "Left Ctrl, Right Ctrl", 1.0f, MatrixKey::kShift},
        {"Key Shift Lock", "LOCK", "", "", 8, 2, "CapsLock", 1.0f, MatrixKey::kShift},
        {"Key A", "A", "", "", 6, 10, "A"},
        {"Key S", "S", "", "", 6, 9, "S"},
        {"Key D", "D", "", "", 6, 8, "D"},
        {"Key F", "F", "", "", 6, 7, "F"},
        {"Key G", "G", "", "", 6, 6, "G"},
        {"Key H", "H", "", "", 6, 5, "H"},
        {"Key J", "J", "", "", 6, 4, "J"},
        {"Key K", "K", "", "", 6, 3, "K"},
        {"Key L", "L", "", "", 6, 2, "L"},
        {"Key ;", ";", "+", "", 6, 1, ";"},
        {"Key :", ":", "*", "", 6, 0, "'"},
        {"Key _", "_", "", "", 7, 0, "Right Alt"},
        {"", "", "", "", -1, 0, "", 1.25f},
        {"Key Keypad 1", "1", "", "", 0, 2, "Keypad 1"},
        {"Key Keypad 2", "2", "", "", 0, 1, "Keypad 2"},
        {"Key Keypad 3", "3", "", "", 0, 0, "Keypad 3"}},
       -0.0f},
      {{{"Key Shift", "SHIFT", "", "", 8, 0, "Left Shift", 1.75f, MatrixKey::kShift},
        {"Key Z", "Z", "", "", 7, 10, "Z"},
        {"Key X", "X", "", "", 7, 9, "X"},
        {"Key C", "C", "", "", 7, 8, "C"},
        {"Key V", "V", "", "", 7, 7, "V"},
        {"Key B", "B", "", "", 7, 6, "B"},
        {"Key N", "N", "", "", 7, 5, "N"},
        {"Key M", "M", "", "", 7, 4, "M"},
        {"Key ,", ",", "<", "", 7, 3, ","},
        {"Key .", ".", ">", "", 7, 2, "."},
        {"Key /", "/", "?", "", 7, 1, "/"},
        {"Key Shift", "SHIFT", "", "", 8, 0, "Right Shift", 1.75f, MatrixKey::kShift}},
       0.6f},
      {{{"Key Space", "", "", "", 3, 9, "Space", 8.0f}},
       2.5f}};
  return kRows;
}

} // namespace vitrine::cores::triton
