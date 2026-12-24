// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The places in the matrix and the legends are those of Enri's drawing of the keys (cmpslv3.stars.ne.jp) and were
// checked by typing on the ROM. The order of the keys in their rows follows from the matrix, five keys at a time.

#include "cores/jr100/keyboard.h"

namespace vitrine::cores::jr100 {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

} // namespace

const std::vector<MatrixRow>& keyboard_rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key 1", "1", "!", "♠", 3, 0, "1"},
        {"Key 2", "2", "\"", "♥", 3, 1, "2"},
        {"Key 3", "3", "#", "♦", 3, 2, "3"},
        {"Key 4", "4", "$", "♣", 3, 3, "4"},
        {"Key 5", "5", "%", "", 3, 4, "5"},
        {"Key 6", "6", "&", "←", 4, 0, "6"},
        {"Key 7", "7", "'", "↓", 4, 1, "7"},
        {"Key 8", "8", "(", "↑", 4, 2, "8"},
        {"Key 9", "9", ")", "→", 4, 3, "9"},
        {"Key 0", "0", "^", "", 4, 4, "0"},
        {"Key -", "-", "=", "", 8, 4, "-"}},
       0.0f},
      {{{"Key Q", "Q", "", "", 2, 0, "Q"},
        {"Key W", "W", "", "", 2, 1, "W"},
        {"Key E", "E", "", "", 2, 2, "E"},
        {"Key R", "R", "", "", 2, 3, "R"},
        {"Key T", "T", "", "", 2, 4, "T"},
        {"Key Y", "Y", "", "", 5, 0, "Y"},
        {"Key U", "U", "@", "", 5, 1, "U"},
        {"Key I", "I", "¥", "", 5, 2, "I"},
        {"Key O", "O", "[", "", 5, 3, "O"},
        {"Key P", "P", "]", "", 5, 4, "P"},
        {"Key Enter", "RETURN", "", "", 8, 3, "Return", 1.0f, kModifier}},
       0.5f},
      {{{"Key Ctrl", "CTRL", "", "", 0, 0, "Left Ctrl, Right Ctrl", 1.0f, kShift},
        {"Key A", "A", "", "", 1, 0, "A"},
        {"Key S", "S", "", "", 1, 1, "S"},
        {"Key D", "D", "", "", 1, 2, "D"},
        {"Key F", "F", "", "", 1, 3, "F"},
        {"Key G", "G", "", "", 1, 4, "G"},
        {"Key H", "H", "", "", 6, 0, "H"},
        {"Key J", "J", "", "", 6, 1, "J"},
        {"Key K", "K", "?", "", 6, 2, "K"},
        {"Key L", "L", "/", "", 6, 3, "L"},
        {"Key ;", ";", "+", "", 6, 4, ";"},
        {"Key :", ":", "*", "", 8, 2, "'"}},
       0.0f},
      {{{"Key Shift", "SHIFT", "", "", 0, 1, "Left Shift, Right Shift", 1.0f, kShift},
        {"Key Z", "Z", "", "", 0, 2, "Z"},
        {"Key X", "X", "", "", 0, 3, "X"},
        {"Key C", "C", "", "", 0, 4, "C"},
        {"Key V", "V", "", "", 7, 0, "V"},
        {"Key B", "B", "", "", 7, 1, "B"},
        {"Key N", "N", "", "", 7, 2, "N"},
        {"Key M", "M", "_", "", 7, 3, "M"},
        {"Key ,", ",", "<", "", 7, 4, ","},
        {"Key .", ".", ">", "", 8, 0, "."},
        {"Key Space", "SPACE", "", "", 8, 1, "Space", 1.0f, kModifier}},
       0.5f},
  };
  return kRows;
}

} // namespace vitrine::cores::jr100
