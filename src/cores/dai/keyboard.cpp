// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The contacts are documented by MAME's DAI driver (src/mame/dai/dai_m.cpp, BSD-3-Clause, Krzysztof Strzecha, Nathan
// Woods); the rows and legends are the machine's, from photographs.

#include "cores/dai/keyboard.h"

namespace vitrine::cores::dai {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;

} // namespace

const std::vector<MatrixRow>& keyboard_rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key Up", "↑", "", "", 0, 6, "Up", 1.0f, kAccent},
        {"Key 1", "1", "!", "", 1, 0, "1"},
        {"Key 2", "2", "\"", "", 2, 0, "2"},
        {"Key 3", "3", "#", "", 3, 0, "3"},
        {"Key 4", "4", "$", "", 4, 0, "4"},
        {"Key 5", "5", "%", "", 5, 0, "5"},
        {"Key 6", "6", "&", "", 6, 0, "6"},
        {"Key 7", "7", "'", "", 7, 0, "7"},
        {"Key 8", "8", "(", "", 0, 1, "8"},
        {"Key 9", "9", ")", "", 1, 1, "9"},
        {"Key 0", "0", "", "", 0, 0, "0"},
        {"Key :", ":", "*", "", 2, 1, "'"},
        {"Key -", "-", "=", "", 5, 1, "-"},
        {"Key Tab", "TAB", "", "", 4, 6, "Tab", 1.0f, kModifier},
        {"Key Break", "BREAK", "", "", 6, 6, "Pause, End", 1.0f, kModifier}},
       0.9f},
      {{{"Key Left", "←", "", "", 2, 6, "Left", 1.0f, kAccent},
        {"Key Right", "→", "", "", 3, 6, "Right", 1.0f, kAccent},
        {"Key Q", "Q", "", "", 1, 4, "Q"},
        {"Key W", "W", "", "", 7, 4, "W"},
        {"Key E", "E", "", "", 5, 2, "E"},
        {"Key R", "R", "", "", 2, 4, "R"},
        {"Key T", "T", "", "", 4, 4, "T"},
        {"Key Y", "Y", "", "", 1, 5, "Y"},
        {"Key U", "U", "", "", 5, 4, "U"},
        {"Key I", "I", "", "", 1, 3, "I"},
        {"Key O", "O", "", "", 7, 3, "O"},
        {"Key P", "P", "", "", 0, 4, "P"},
        {"Key ^", "^", "~", "", 4, 5, "="},
        {"Key Enter", "RETURN", "", "", 0, 2, "Return", 1.8f, kModifier}},
       0.3f},
      {{{"Key Down", "↓", "", "", 1, 6, "Down", 1.0f, kAccent},
        {"Key Ctrl", "CTRL", "", "", 5, 6, "Left Ctrl, Right Ctrl", 1.0f, MatrixKey::kShift},
        {"Key A", "A", "", "", 1, 2, "A"},
        {"Key S", "S", "", "", 3, 4, "S"},
        {"Key D", "D", "", "", 4, 2, "D"},
        {"Key F", "F", "", "", 6, 2, "F"},
        {"Key G", "G", "", "", 7, 2, "G"},
        {"Key H", "H", "", "", 0, 3, "H"},
        {"Key J", "J", "", "", 2, 3, "J"},
        {"Key K", "K", "", "", 3, 3, "K"},
        {"Key L", "L", "", "", 4, 3, "L"},
        {"Key ;", ";", "+", "", 3, 1, ";"},
        {"Key [", "[", "]", "", 3, 5, "["},
        {"Key Delete", "DEL CHAR", "", "", 7, 5, "Backspace, Delete", 1.0f, kModifier},
        {"Key Repeat", "REPEAT", "", "", 6, 5, "Right Alt", 1.0f, kModifier}},
       0.4f},
      {{{"Key Shift", "SHIFT", "", "", 7, 6, "Left Shift", 1.8f, MatrixKey::kShift},
        {"Key Z", "Z", "", "", 2, 5, "Z"},
        {"Key X", "X", "", "", 0, 5, "X"},
        {"Key C", "C", "", "", 3, 2, "C"},
        {"Key V", "V", "", "", 6, 4, "V"},
        {"Key B", "B", "", "", 2, 2, "B"},
        {"Key N", "N", "", "", 6, 3, "N"},
        {"Key M", "M", "", "", 5, 3, "M"},
        {"Key ,", ",", "<", "", 4, 1, ","},
        {"Key .", ".", ">", "", 6, 1, "."},
        {"Key /", "/", "?", "", 7, 1, "/"},
        {"Key Shift", "SHIFT", "", "", 7, 6, "Right Shift", 1.8f, MatrixKey::kShift}},
       0.7f},
      {{{"Key Space", "", "", "", 5, 5, "Space", 8.4f}},
       3.7f}};
  return kRows;
}

} // namespace vitrine::cores::dai
