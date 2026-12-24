// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The contacts and legends are those of MAME's Pegasus driver (src/mame/tab.nz/pegasus.cpp, BSD-3-Clause, Robbbert);
// the places of the keys are an ordinary terminal keyboard's.

#include "cores/pegasus/keyboard.h"

namespace vitrine::cores::pegasus {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;

} // namespace

const std::vector<MatrixRow>& keyboard_rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key Escape", "ESC", "", "", 6, 3, "Insert", 1.0f, kModifier},
        {"Key 1", "1", "!", "", 5, 3, "1"},
        {"Key 2", "2", "@", "", 4, 2, "2"},
        {"Key 3", "3", "#", "", 4, 3, "3"},
        {"Key 4", "4", "$", "", 3, 2, "4"},
        {"Key 5", "5", "%", "", 2, 0, "5"},
        {"Key 6", "6", "^", "", 2, 2, "6"},
        {"Key 7", "7", "&", "", 3, 1, "7"},
        {"Key 8", "8", "*", "", 2, 1, "8"},
        {"Key 9", "9", "(", "", 1, 1, "9"},
        {"Key 0", "0", ")", "", 0, 1, "0"},
        {"Key -", "-", "_", "", 1, 0, "-"},
        {"Key =", "=", "+", "", 0, 0, "="},
        {"Key `", "`", "~", "", 2, 3, "`"},
        {"Key Backspace", "BACK SPACE", "", "", 0, 2, "Backspace", 1.0f, kModifier},
        {"Key Break", "BREAK", "", "", 0, 3, "Pause, End", 1.0f, kModifier}},
       0.0f},
      {{{"Key Tab", "TAB", "", "", 6, 2, "Tab", 1.4f, kModifier},
        {"Key Q", "Q", "", "", 5, 1, "Q"},
        {"Key W", "W", "", "", 4, 1, "W"},
        {"Key E", "E", "", "", 5, 0, "E"},
        {"Key R", "R", "", "", 4, 0, "R"},
        {"Key T", "T", "", "", 3, 0, "T"},
        {"Key Y", "Y", "", "", 3, 7, "Y"},
        {"Key U", "U", "", "", 2, 6, "U"},
        {"Key I", "I", "", "", 1, 5, "I"},
        {"Key O", "O", "", "", 1, 7, "O"},
        {"Key P", "P", "", "", 0, 7, "P"},
        {"Key [", "[", "]", "", 1, 2, "["},
        {"Key {", "{", "}", "", 7, 7, "]"},
        {"Key Line Feed", "LINE FEED", "", "", 5, 4, "Page Down", 1.0f, kModifier},
        {"Key Delete", "DEL", "", "", 1, 3, "Delete", 1.0f, kModifier}},
       0.0f},
      {{{"Key Ctrl", "CTRL", "", "", 7, 3, "Left Ctrl, Right Ctrl", 1.0f, MatrixKey::kShift},
        {"Key Caps Lock", "CAPS LOCK", "", "", 7, 2, "Caps Lock", 1.0f, kModifier},
        {"Key A", "A", "", "", 6, 1, "A"},
        {"Key S", "S", "", "", 7, 1, "S"},
        {"Key D", "D", "", "", 5, 6, "D"},
        {"Key F", "F", "", "", 4, 7, "F"},
        {"Key G", "G", "", "", 2, 7, "G"},
        {"Key H", "H", "", "", 3, 6, "H"},
        {"Key J", "J", "", "", 2, 5, "J"},
        {"Key K", "K", "", "", 1, 6, "K"},
        {"Key L", "L", "", "", 0, 6, "L"},
        {"Key ;", ";", ":", "", 0, 5, ";"},
        {"Key '", "'", "\"", "", 1, 4, "'"},
        {"Key Enter", "RETURN", "", "", 6, 5, "Return", 2.0f, kModifier}},
       0.0f},
      {{{"Key Shift", "SHIFT", "", "", 7, 4, "Left Shift", 2.3f, MatrixKey::kShift},
        {"Key Z", "Z", "", "", 7, 6, "Z"},
        {"Key X", "X", "", "", 6, 6, "X"},
        {"Key C", "C", "", "", 4, 6, "C"},
        {"Key V", "V", "", "", 6, 0, "V"},
        {"Key B", "B", "", "", 7, 0, "B"},
        {"Key N", "N", "", "", 5, 7, "N"},
        {"Key M", "M", "", "", 5, 5, "M"},
        {"Key ,", ",", "<", "", 4, 5, ","},
        {"Key .", ".", ">", "", 3, 5, "."},
        {"Key /", "/", "?", "", 2, 4, "/"},
        {"Key \\", "\\", "|", "", 0, 4, "\\"},
        {"Key Right Shift", "SHIFT", "", "", 3, 4, "Right Shift", 2.3f, MatrixKey::kShift}},
       0.0f},
      {{{"Key Left Blank", "", "", "", 6, 7, "Page Up", 1.0f, kModifier},
        {"Key Space", "", "", "", 6, 4, "Space", 8.0f},
        {"Key Right Blank", "", "", "", 7, 5, "Home", 1.0f, kModifier}},
       2.8f}};
  return kRows;
}

} // namespace vitrine::cores::pegasus
