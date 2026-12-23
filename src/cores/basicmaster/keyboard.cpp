// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The places in the matrix are those of MAME's driver (src/mame/hitachi/bmjr.cpp, BSD-3-Clause) and were checked by
// typing on the ROM. The rows and legends are those of an MB-6880, the first Basic Master, in a photograph (Commons,
// "Hitachi Basic Master MB-6880.jpg"); the Jr's keys have not been compared with it.

#include "cores/basicmaster/keyboard.h"

namespace vitrine::cores::basicmaster {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kShift = MatrixKey::kShift;

} // namespace

const std::vector<MatrixRow>& keyboard_rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key 1", "1", "!", "ヌ", 0, 3, "1"},
        {"Key 2", "2", "\"", "フ", 1, 3, "2"},
        {"Key 3", "3", "#", "ア", 2, 3, "3"},
        {"Key 4", "4", "$", "ウ", 3, 3, "4"},
        {"Key 5", "5", "%", "エ", 4, 3, "5"},
        {"Key 6", "6", "&", "オ", 5, 3, "6"},
        {"Key 7", "7", "'", "ヤ", 6, 3, "7"},
        {"Key 8", "8", "(", "ユ", 7, 3, "8"},
        {"Key 9", "9", ")", "ヨ", 8, 3, "9"},
        {"Key 0", "0", "", "ワ", 9, 3, "0"},
        {"Key -", "-", "=", "ホ", 10, 3, "-"},
        {"Key ^", "^", "→", "ヘ", 11, 3, "=, Right"},
        {"Key Yen", "¥", "←", "ー", 12, 3, "\\, Left"},
        {"Key Delete", "後退", "", "", 12, 2, "Backspace", 1.0f, kModifier}},
       0.6f},
      {{{kBreakKey, "BREAK", "", "", -1, 0, "PageUp", 1.0f, kAccent},
        {"Key Q", "Q", "", "タ", 0, 2, "Q"},
        {"Key W", "W", "", "テ", 1, 2, "W"},
        {"Key E", "E", "", "イ", 2, 2, "E"},
        {"Key R", "R", "", "ス", 3, 2, "R"},
        {"Key T", "T", "", "カ", 4, 2, "T"},
        {"Key Y", "Y", "", "ン", 5, 2, "Y"},
        {"Key U", "U", "", "ナ", 6, 2, "U"},
        {"Key I", "I", "", "ニ", 7, 2, "I"},
        {"Key O", "O", "", "ラ", 8, 2, "O"},
        {"Key P", "P", "", "セ", 9, 2, "P"},
        {"Key @", "@", "↑", "゛", 10, 2, "[, Up"},
        {"Key [", "[", "↓", "゜", 11, 2, "], Down"},
        {"Key Enter", "復改", "", "", 12, 1, "Return", 1.9f, kModifier}},
       0.0f},
      {{{kShiftKey, "英記号", "", "", -1, 0, "Left Shift, Right Shift", 1.0f, kShift},
        {"Key A", "A", "", "チ", 0, 1, "A"},
        {"Key S", "S", "", "ト", 1, 1, "S"},
        {"Key D", "D", "", "シ", 2, 1, "D"},
        {"Key F", "F", "", "ハ", 3, 1, "F"},
        {"Key G", "G", "", "キ", 4, 1, "G"},
        {"Key H", "H", "", "ク", 5, 1, "H"},
        {"Key J", "J", "", "マ", 6, 1, "J"},
        {"Key K", "K", "", "ノ", 7, 1, "K"},
        {"Key L", "L", "", "リ", 8, 1, "L"},
        {"Key ;", ";", "+", "レ", 9, 1, ";"},
        {"Key :", ":", "*", "ケ", 10, 1, "'"},
        {"Key ]", "]", "", "ム", 11, 1, "`"},
        {kKanaShiftKey, "カナ記号", "", "", -1, 0, "Left Alt", 1.0f, kShift}},
       0.4f},
      {{{kAlphabetKey, "英数", "", "", -1, 0, "Left Ctrl", 1.0f, kModifier},
        {"Key Z", "Z", "", "ツ", 0, 0, "Z"},
        {"Key X", "X", "", "サ", 1, 0, "X"},
        {"Key C", "C", "", "ソ", 2, 0, "C"},
        {"Key V", "V", "", "ヒ", 3, 0, "V"},
        {"Key B", "B", "", "コ", 4, 0, "B"},
        {"Key N", "N", "", "ミ", 5, 0, "N"},
        {"Key M", "M", "", "モ", 6, 0, "M"},
        {"Key ,", ",", "<", "ネ", 7, 0, ","},
        {"Key .", ".", ">", "ル", 8, 0, "."},
        {"Key /", "/", "?", "メ", 9, 0, "/"},
        {"Key _", "_", "", "ロ", 10, 0, "End"},
        {kKanaKey, "カナ", "", "", -1, 0, "Right Ctrl", 1.0f, kModifier}},
       0.7f},
      {{{"Key Space", "SPACE", "", "", 11, 0, "Space", 8.5f}}, 2.7f},
  };
  return kRows;
}

} // namespace vitrine::cores::basicmaster
