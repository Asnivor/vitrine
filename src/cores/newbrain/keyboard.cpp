// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The places in the matrix are those of MAME's NewBrain driver (src/mame/newbury/newbrain.cpp, BSD-3-Clause, Curt
// Coder); that of ESCAPE, which it leaves out, comes from the ROM's own table of keys at &A1A7. The rows and legends
// are the English machine's, from photographs.

#include "cores/newbrain/keyboard.h"

namespace vitrine::cores::newbrain {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

} // namespace

const std::vector<MatrixRow>& keyboard_rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key 1", "1", "!", "", 8, 2, "1"},
        {"Key 2", "2", "\"", "", 7, 2, "2"},
        {"Key 3", "3", "#", "", 6, 2, "3"},
        {"Key 4", "4", "$", "", 5, 2, "4"},
        {"Key 5", "5", "%", "", 4, 2, "5"},
        {"Key 6", "6", "&", "", 3, 2, "6"},
        {"Key 7", "7", "'", "", 2, 2, "7"},
        {"Key 8", "8", "", "", 2, 1, "8"},
        {"Key 9", "9", "", "", 3, 1, "9"},
        {"Key 0", "Ø", "", "", 4, 1, "0"},
        {"Key (", "(", "[", "", 5, 1, "["},
        {"Key )", ")", "]", "", 6, 1, "]"},
        {"Key *", "*", "£", "", 7, 1, "\\"}},
       0.3f},
      {{{"Key Q", "Q", "", "", 13, 2, "Q"},
        {"Key W", "W", "", "", 12, 2, "W"},
        {"Key E", "E", "", "", 11, 2, "E"},
        {"Key R", "R", "", "", 10, 2, "R"},
        {"Key T", "T", "", "", 9, 2, "T"},
        {"Key Y", "Y", "", "", 4, 0, "Y"},
        {"Key U", "U", "", "", 2, 0, "U"},
        {"Key I", "I", "", "", 3, 0, "I"},
        {"Key O", "O", "", "", 5, 0, "O"},
        {"Key P", "P", "", "", 9, 1, "P"},
        {"Key =", "=", "@", "", 10, 1, "="},
        {"Key -", "-", "\\", "", 11, 1, "-"},
        {"Key Escape", "ESCAPE", "", "", 14, 1, "PageUp", 1.0f, kModifier}},
       0.8f},
      {{{"Key Control", "CONTROL", "", "", 15, 3, "Left Ctrl, Right Ctrl", 1.0f, kShift},
        {"Key A", "A", "", "", 13, 0, "A"},
        {"Key S", "S", "", "", 12, 0, "S"},
        {"Key D", "D", "", "", 11, 0, "D"},
        {"Key F", "F", "", "", 10, 0, "F"},
        {"Key G", "G", "", "", 9, 0, "G"},
        {"Key H", "H", "", "", 8, 0, "H"},
        {"Key J", "J", "", "", 2, 3, "J"},
        {"Key K", "K", "", "", 13, 3, "K"},
        {"Key L", "L", "", "", 6, 0, "L"},
        {"Key ;", ";", ":", "", 7, 0, ";"},
        {"Key +", "+", "^", "", 12, 1, "'"},
        {"Key New Line", "NEW LINE", "", "", 13, 1, "Return", 1.0f, kModifier}},
       0.0f},
      {{{"Key Shift", "SHIFT", "", "", 15, 0, "Left Shift, Right Shift", 1.0f, kShift},
        {"Key Z", "Z", "", "", 11, 3, "Z"},
        {"Key X", "X", "", "", 10, 3, "X"},
        {"Key C", "C", "", "", 9, 3, "C"},
        {"Key V", "V", "", "", 8, 3, "V"},
        {"Key B", "B", "", "", 7, 3, "B"},
        {"Key N", "N", "", "", 3, 3, "N"},
        {"Key M", "M", "", "", 4, 3, "M"},
        {"Key ,", ",", "<", "", 5, 3, ","},
        {"Key .", ".", ">", "", 6, 3, "."},
        {"Key /", "/", "?", "", 14, 0, "/"},
        {"Key Shift", "SHIFT", "", "", 15, 0, "", 1.0f, kShift},
        {"Key Video Text", "VIDEO TEXT", "", "", 8, 1, "Tab", 1.0f, kModifier}},
       0.5f},
      {{{"Key Graphics", "GRAPHICS", "", "", 15, 1, "Left Alt", 1.0f, kShift},
        {"Key Repeat", "REPEAT", "", "", 15, 2, "PageDown", 1.0f, kModifier},
        {"Key Home", "HOME", "", "", 14, 3, "Home", 1.0f, kModifier},
        {"Key Insert", "INSERT", "", "", 12, 3, "Insert", 1.0f, kModifier},
        {"Key Space", "", "", "", 14, 2, "Space", 4.0f},
        {"Key Left", "←", "", "", 1, 2, "Left, Backspace"},
        {"Key Up", "↑", "", "", 1, 3, "Up"},
        {"Key Down", "↓", "", "", 1, 0, "Down"},
        {"Key Right", "→", "", "", 1, 1, "Right"},
        {"Key Stop", "STOP", "", "", 0, 1, "End", 1.0f, kModifier}},
       0.2f},
  };
  return kRows;
}

} // namespace vitrine::cores::newbrain
