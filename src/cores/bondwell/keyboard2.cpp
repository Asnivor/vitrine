// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/bondwell/bw2.cpp (BSD-3-Clause, copyright-holders Curt Coder)

#include "cores/bondwell/keyboard2.h"

namespace vitrine::cores::bondwell {

// The lines and contacts are the machine's; where some keys stand beside the letters is a guess.
const std::vector<MatrixRow>& keyboard2_rows() {
  constexpr auto kModifier = MatrixKey::kModifier;
  constexpr auto kShift = MatrixKey::kShift;
  static const std::vector<MatrixRow> kRows = {
      {{{"Key F1", "F1", "", "", 8, 7, "F1", 1.0f, kModifier},
        {"Key F2", "F2", "", "", 7, 7, "F2", 1.0f, kModifier},
        {"Key F3", "F3", "", "", 6, 7, "F3", 1.0f, kModifier},
        {"Key F4", "F4", "", "", 5, 7, "F4", 1.0f, kModifier},
        {"Key F5", "F5", "", "", 4, 7, "F5", 1.0f, kModifier},
        {"Key F6", "F6", "", "", 3, 7, "F6", 1.0f, kModifier},
        {"Key F7", "F7", "", "", 2, 7, "F7", 1.0f, kModifier},
        {"Key F8", "F8", "", "", 1, 7, "F8", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 6.0f}}},
      {{{"Key Esc", "ESC", "", "", 4, 0, "Escape", 1.0f, kModifier},
        {"Key 1", "1", "!", "", 5, 0, "1"},
        {"Key 2", "2", "\"", "", 8, 6, "2"},
        {"Key 3", "3", "#", "", 7, 6, "3"},
        {"Key 4", "4", "$", "", 6, 6, "4"},
        {"Key 5", "5", "%", "", 5, 6, "5"},
        {"Key 6", "6", "&", "", 4, 6, "6"},
        {"Key 7", "7", "'", "", 3, 6, "7"},
        {"Key 8", "8", "(", "", 2, 6, "8"},
        {"Key 9", "9", ")", "", 1, 6, "9"},
        {"Key 0", "0", "_", "", 0, 6, "0"},
        {"Key -", "-", "=", "", 7, 1, "-"},
        {"Key ^", "^", "~", "", 2, 1, "="},
        {"Key BS", "BS", "", "", 0, 1, "Backspace", 1.0f, kModifier}}},
      {{{"Key Tab", "TAB", "", "", 3, 0, "Tab", 1.25f, kModifier},
        {"Key Q", "Q", "", "", 8, 5, "Q"},
        {"Key W", "W", "", "", 7, 5, "W"},
        {"Key E", "E", "", "", 6, 5, "E"},
        {"Key R", "R", "", "", 5, 5, "R"},
        {"Key T", "T", "", "", 4, 5, "T"},
        {"Key Y", "Y", "", "", 3, 5, "Y"},
        {"Key U", "U", "", "", 2, 5, "U"},
        {"Key I", "I", "", "", 1, 5, "I"},
        {"Key O", "O", "", "", 0, 5, "O"},
        {"Key P", "P", "", "", 6, 1, "P"},
        {"Key @", "@", "`", "", 6, 0, "`"},
        {"Key [", "[", "{", "", 2, 2, "["},
        {"Key Del", "DEL", "", "", 0, 7, "Delete", 1.0f, kModifier}}},
      {{{"Key Ctrl", "CTRL", "", "", 7, 0, "Left Ctrl, Right Ctrl", 1.5f, kShift},
        {"Key A", "A", "", "", 8, 4, "A"},
        {"Key S", "S", "", "", 7, 4, "S"},
        {"Key D", "D", "", "", 6, 4, "D"},
        {"Key F", "F", "", "", 5, 4, "F"},
        {"Key G", "G", "", "", 4, 4, "G"},
        {"Key H", "H", "", "", 3, 4, "H"},
        {"Key J", "J", "", "", 2, 4, "J"},
        {"Key K", "K", "", "", 1, 4, "K"},
        {"Key L", "L", "", "", 0, 4, "L"},
        {"Key ;", ";", "+", "", 1, 1, ";"},
        {"Key :", ":", "*", "", 3, 1, "'"},
        {"Key ]", "]", "}", "", 1, 2, "]"},
        {"Key Return", "ENTER", "", "", 3, 2, "Return", 1.5f, kModifier}}},
      {{{"Key Shift", "SHIFT", "", "", 8, 0, "Left Shift, Right Shift", 2.0f, kShift},
        {"Key Z", "Z", "", "", 8, 3, "Z"},
        {"Key X", "X", "", "", 7, 3, "X"},
        {"Key C", "C", "", "", 6, 3, "C"},
        {"Key V", "V", "", "", 5, 3, "V"},
        {"Key B", "B", "", "", 4, 3, "B"},
        {"Key N", "N", "", "", 3, 3, "N"},
        {"Key M", "M", "", "", 2, 3, "M"},
        {"Key ,", ",", "<", "", 1, 3, ","},
        {"Key .", ".", ">", "", 0, 3, "."},
        {"Key /", "/", "?", "", 0, 2, "/"},
        {"Key \\", "\\", "|", "", 7, 2, "\\"},
        {"Key Up", "↑", "", "", 6, 2, "Up", 1.0f, kModifier}}},
      {{{"Key Caps Lock", "CAPS", "", "", 9, 0, "CapsLock", 1.25f, kModifier},
        {"", "", "", "", -1, 0, "", 1.0f},
        {"Key Space", " ", "", "", 8, 2, "Space", 7.0f},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key Left", "←", "", "", 0, 0, "Left", 1.0f, kModifier},
        {"Key Down", "↓", "", "", 2, 0, "Down", 1.0f, kModifier},
        {"Key Right", "→", "", "", 1, 0, "Right", 1.0f, kModifier}}}};
  return kRows;
}

} // namespace vitrine::cores::bondwell
