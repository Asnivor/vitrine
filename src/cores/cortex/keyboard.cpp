// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The contacts are documented by MAME's driver (src/mame/skeleton/cortex.cpp, BSD-3-Clause, Robbbert). The keys that
// don't go through the encoder are on the ninth line here.

#include "cores/cortex/keyboard.h"

namespace vitrine::cores::cortex {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;

} // namespace

const std::vector<MatrixRow>& keyboard_rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key Esc", "ESC", "", "", 5, 10, "Escape", 1.0f, kModifier},
        {"Key 1", "1", "!", "", 7, 8, "1"},
        {"Key 2", "2", "\"", "", 7, 7, "2"},
        {"Key 3", "3", "#", "", 7, 6, "3"},
        {"Key 4", "4", "$", "", 7, 5, "4"},
        {"Key 5", "5", "%", "", 7, 4, "5"},
        {"Key 6", "6", "&", "", 7, 3, "6"},
        {"Key 7", "7", "'", "", 7, 2, "7"},
        {"Key 8", "8", "(", "", 7, 1, "8"},
        {"Key 9", "9", ")", "", 7, 0, "9"},
        {"Key 0", "0", "", "", 3, 0, "0"},
        {"Key -", "-", "=", "", 2, 0, "-"},
        {"Key ^", "^", "~", "", 7, 9, "="},
        {"Key \\", "\\", "|", "", 7, 10, "\\"},
        {"Key Rub Out", "RUB", "", "", 3, 10, "Backspace", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key Home", "HOME", "", "", 2, 3, "Home", 1.0f, kAccent},
        {"Key Up", "\xE2\x86\x91", "", "", 6, 10, "Up", 1.0f, kAccent},
        {"Key Clear", "CLR", "", "", 5, 9, "Page Up", 1.0f, kAccent}},
       0.0f},
      {{{"Key Q", "Q", "", "", 6, 8, "Q"},
        {"Key W", "W", "", "", 6, 7, "W"},
        {"Key E", "E", "", "", 6, 6, "E"},
        {"Key R", "R", "", "", 6, 5, "R"},
        {"Key T", "T", "", "", 6, 4, "T"},
        {"Key Y", "Y", "", "", 6, 3, "Y"},
        {"Key U", "U", "", "", 6, 2, "U"},
        {"Key I", "I", "", "", 6, 1, "I"},
        {"Key O", "O", "", "", 6, 0, "O"},
        {"Key P", "P", "", "", 3, 2, "P"},
        {"Key @", "@", "`", "", 3, 4, "'"},
        {"Key [", "[", "{", "", 3, 6, "["},
        {"Key Enter", "RETURN", "", "", 3, 8, "Return", 2.0f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key Left", "\xE2\x86\x90", "", "", 3, 5, "Left", 1.0f, kAccent},
        {"Key Edit", "EDIT", "", "", 0, 5, "End", 1.0f, kAccent},
        {"Key Right", "\xE2\x86\x92", "", "", 6, 9, "Right", 1.0f, kAccent}},
       0.5f},
      {{{"Key Ctrl", "CTRL", "", "", 8, 1, "Left Ctrl, Right Ctrl", 1.0f, MatrixKey::kShift},
        {"Key A", "A", "", "", 5, 8, "A"},
        {"Key S", "S", "", "", 5, 7, "S"},
        {"Key D", "D", "", "", 5, 6, "D"},
        {"Key F", "F", "", "", 5, 5, "F"},
        {"Key G", "G", "", "", 5, 4, "G"},
        {"Key H", "H", "", "", 5, 3, "H"},
        {"Key J", "J", "", "", 5, 2, "J"},
        {"Key K", "K", "", "", 5, 1, "K"},
        {"Key L", "L", "", "", 5, 0, "L"},
        {"Key ;", ";", "+", "", 4, 0, ";"},
        {"Key :", ":", "*", "", 3, 1, "`"},
        {"Key ]", "]", "}", "", 3, 7, "]"},
        {"Key Caps Lock", "CAPS", "", "", 8, 2, "CapsLock", 1.25f, MatrixKey::kShift},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key Insert", "INS", "", "", 1, 6, "Insert", 1.0f, kAccent},
        {"Key Down", "\xE2\x86\x93", "", "", 3, 9, "Down", 1.0f, kAccent},
        {"Key Delete", "DEL", "", "", 1, 7, "Delete", 1.0f, kAccent}},
       0.25f},
      {{{"Key Shift", "SHIFT", "", "", 8, 0, "Left Shift", 1.75f, MatrixKey::kShift},
        {"Key Z", "Z", "", "", 4, 10, "Z"},
        {"Key X", "X", "", "", 4, 9, "X"},
        {"Key C", "C", "", "", 4, 8, "C"},
        {"Key V", "V", "", "", 4, 7, "V"},
        {"Key B", "B", "", "", 4, 6, "B"},
        {"Key N", "N", "", "", 4, 5, "N"},
        {"Key M", "M", "", "", 4, 4, "M"},
        {"Key ,", ",", "<", "", 4, 3, ","},
        {"Key .", ".", ">", "", 4, 2, "."},
        {"Key /", "/", "?", "", 4, 1, "/"},
        {"Key Shift", "SHIFT", "", "", 8, 0, "Right Shift", 1.75f, MatrixKey::kShift},
        {"Key Graph", "GRAPH", "", "", 8, 3, "Page Down", 1.25f, MatrixKey::kShift},
        {"Key Repeat", "REPT", "", "", 8, 4, "Right Alt", 1.25f, MatrixKey::kShift}},
       0.0f},
      {{{"Key Space", "", "", "", 2, 8, "Space", 8.0f}},
       3.0f}};
  return kRows;
}

} // namespace vitrine::cores::cortex
