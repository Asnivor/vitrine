// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The places in the matrix are those of MAME's Tiki 100 driver (src/mame/tiki/tiki100.cpp, BSD-3-Clause, Curt Coder);
// the rows and legends are a Kontiki 100's in the library of the University of Oslo's informatics department.

#include "cores/tiki100/keyboard.h"

namespace vitrine::cores::tiki100 {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kShift = MatrixKey::kShift;

constexpr MatrixKey gap(float width) {
  MatrixKey key;
  key.width = width;
  return key;
}

} // namespace

const std::vector<MatrixRow>& keyboard_rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key Grafikk", "GRAFIKK", "", "", 1, 0, "Left Alt", 1.0f, kModifier},
        {"Key 1", "1", "!", "", 1, 1, "1"},
        {"Key 2", "2", "\"", "", 2, 0, "2"},
        {"Key 3", "3", "#", "", 2, 4, "3"},
        {"Key 4", "4", "$", "", 3, 0, "4"},
        {"Key 5", "5", "%", "", 3, 4, "5"},
        {"Key 6", "6", "&", "", 4, 0, "6"},
        {"Key 7", "7", "/", "", 4, 4, "7"},
        {"Key 8", "8", "(", "", 5, 0, "8"},
        {"Key 9", "9", ")", "", 5, 4, "9"},
        {"Key 0", "0", "=", "", 6, 0, "0"},
        {"Key +", "+", "?", "", 6, 4, "-"},
        {"Key @", "@", "`", "", 7, 0, "="},
        {"Key Utvid", "UTVID", "", "", 7, 4, "Insert", 1.0f, kModifier},
        {"Key Slett", "SLETT", "", "", 0, 6, "Backspace", 1.0f, kModifier},
        gap(0.5f),
        {"Key F1", "F1", "", "", 7, 5, "Right Alt+F1", 1.0f, kModifier},
        {"Key F2", "F2", "", "", 8, 0, "Right Alt+F2", 1.0f, kModifier},
        {"Key F3", "F3", "", "", 8, 1, "Right Alt+F3", 1.0f, kModifier},
        gap(0.5f),
        {"Key Keypad +", "+", "", "", 9, 0, "Keypad Plus"},
        {"Key Keypad -", "-", "", "", 9, 1, "Keypad -"},
        {"Key Keypad *", "*", "", "", 9, 2, "Keypad *"},
        {"Key Keypad /", "/", "", "", 0, 5, "Keypad /"}},
       1.2f},
      {{{"Key Bryt", "BRYT", "", "", 0, 2, "Escape", 1.0f, kModifier},
        {"Key Ctrl", "CTRL", "", "", 0, 0, "Left Ctrl, Right Ctrl", 1.0f, kShift},
        {"Key Q", "Q", "", "", 1, 6, "Q"},
        {"Key W", "W", "", "", 2, 1, "W"},
        {"Key E", "E", "", "", 2, 5, "E"},
        {"Key R", "R", "", "", 3, 1, "R"},
        {"Key T", "T", "", "", 3, 5, "T"},
        {"Key Y", "Y", "", "", 4, 1, "Y"},
        {"Key U", "U", "", "", 4, 5, "U"},
        {"Key I", "I", "", "", 5, 1, "I"},
        {"Key O", "O", "", "", 5, 5, "O"},
        {"Key P", "P", "", "", 6, 1, "P"},
        {"Key Å", "Å", "", "", 6, 5, "["},
        {"Key ^", "^", "|", "", 7, 1, "]"},
        {"Key Hjelp", "HJELP", "", "", 6, 7, "Right Alt+F7", 1.0f, kModifier},
        gap(1.2f),
        {"Key F4", "F4", "", "", 7, 6, "Right Alt+F4", 1.0f, kModifier},
        {"Key F5", "F5", "", "", 8, 2, "Right Alt+F5", 1.0f, kModifier},
        {"Key F6", "F6", "", "", 8, 3, "Right Alt+F6", 1.0f, kModifier},
        gap(0.5f),
        {"Key Keypad 7", "7", "", "", 9, 3, "Keypad 7"},
        {"Key Keypad 8", "8", "", "", 9, 4, "Keypad 8"},
        {"Key Keypad 9", "9", "", "", 9, 5, "Keypad 9"},
        {"Key Keypad %", "%", "", "", 9, 6, "Numlock"}},
       0.5f},
      {{{"Key Angre", "ANGRE", "", "", 1, 2, "Delete", 1.0f, kModifier},
        {"Key Lock", "LOCK", "", "", 1, 7, "CapsLock"},
        {"Key A", "A", "", "", 1, 3, "A"},
        {"Key S", "S", "", "", 2, 2, "S"},
        {"Key D", "D", "", "", 2, 6, "D"},
        {"Key F", "F", "", "", 3, 2, "F"},
        {"Key G", "G", "", "", 3, 6, "G"},
        {"Key H", "H", "", "", 4, 2, "H"},
        {"Key J", "J", "", "", 4, 6, "J"},
        {"Key K", "K", "", "", 5, 2, "K"},
        {"Key L", "L", "", "", 5, 6, "L"},
        {"Key Ø", "Ø", "", "", 6, 2, ";"},
        {"Key Æ", "Æ", "", "", 6, 6, "'"},
        {"Key '", "'", "*", "", 7, 2, "\\"},
        {"Key Return", "↵", "", "", 0, 3, "Return", 1.2f, kModifier},
        gap(1.2f),
        {"Key Page Up", "PG ↑", "", "", 7, 7, "PageUp", 1.0f, kAccent},
        {"Key Up", "↑", "", "", 8, 4, "Up", 1.0f, kAccent},
        {"Key Page Down", "PG ↓", "", "", 8, 5, "PageDown", 1.0f, kAccent},
        gap(0.5f),
        {"Key Keypad 4", "4", "", "", 10, 0, "Keypad 4"},
        {"Key Keypad 5", "5", "", "", 10, 1, "Keypad 5"},
        {"Key Keypad 6", "6", "", "", 10, 2, "Keypad 6"},
        {"Key Keypad =", "=", "", "", 9, 7, "#"}},
       0.3f},
      {{{"Key Shift", "SHIFT", "", "", 0, 1, "Left Shift, Right Shift", 1.7f, kShift},
        {"Key <", "<", ">", "", 1, 4, "NonUSBackslash"},
        {"Key Z", "Z", "", "", 1, 5, "Z"},
        {"Key X", "X", "", "", 2, 3, "X"},
        {"Key C", "C", "", "", 2, 7, "C"},
        {"Key V", "V", "", "", 3, 3, "V"},
        {"Key B", "B", "", "", 3, 7, "B"},
        {"Key N", "N", "", "", 4, 3, "N"},
        {"Key M", "M", "", "", 4, 7, "M"},
        {"Key ,", ",", ";", "", 5, 3, ","},
        {"Key .", ".", ":", "", 5, 7, "."},
        {"Key -", "-", "_", "", 6, 3, "/"},
        {"Key Shift", "SHIFT", "", "", 0, 1, "", 1.8f, kShift},
        gap(1.9f),
        {"Key Left", "←", "", "", 7, 3, "Left", 1.0f, kAccent},
        {"Key Home", "↖", "", "", 11, 0, "Home", 1.0f, kAccent},
        {"Key Right", "→", "", "", 11, 1, "Right", 1.0f, kAccent},
        gap(0.5f),
        {"Key Keypad 1", "1", "", "", 10, 4, "Keypad 1"},
        {"Key Keypad 2", "2", "", "", 11, 2, "Keypad 2"},
        {"Key Keypad 3", "3", "", "", 11, 3, "Keypad 3"},
        {"Key Keypad Enter", "↵", "", "", 11, 4, "Keypad Enter", 1.0f, kModifier}},
       0.0f},
      {{{"Key Space", "", "", "", 0, 4, "Space", 8.6f},
        gap(4.5f),
        {"Key Back Tab", "⇤", "", "", 8, 6, "End", 1.0f, kAccent},
        {"Key Down", "↓", "", "", 8, 7, "Down", 1.0f, kAccent},
        {"Key Tab", "⇥", "", "", 10, 3, "Tab", 1.0f, kAccent},
        gap(0.5f),
        {"Key Keypad 0", "0", "", "", 10, 5, "Keypad 0", 2.0f},
        {"Key Keypad .", ".", "", "", 10, 6, "Keypad ."}},
       3.6f},
  };
  return kRows;
}

} // namespace vitrine::cores::tiki100
