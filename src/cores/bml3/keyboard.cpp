// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/bml3/keyboard.h"

namespace vitrine::cores::bml3 {
namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kShift = MatrixKey::kShift;

} // namespace

// The numbers are those of the ROM and of MAME's driver (src/mame/hitachi/bml3.cpp), read for the facts, and those of
// the characters were checked by typing on the ROM. The kana are in their places on a JIS keyboard, whose rows these
// are, with the machine's other keys round them: no photograph of the real one was at hand.
const std::vector<MatrixRow>& keyboard_rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{kBreakKey, "BREAK", "", "", -1, 0, "PageUp", 1.25f, kAccent},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key PF1", "PF1", "", "", 2, 16, "F1", 1.5f, kModifier},
        {"Key PF2", "PF2", "", "", 2, 17, "F2", 1.5f, kModifier},
        {"Key PF3", "PF3", "", "", 2, 18, "F3", 1.5f, kModifier},
        {"Key PF4", "PF4", "", "", 2, 19, "F4", 1.5f, kModifier},
        {"Key PF5", "PF5", "", "", 2, 20, "F5", 1.5f, kModifier},
        {"", "", "", "", -1, 0, "", 4.75f},
        {"Key Home", "HOME", "", "", 1, 14, "Home", 1.0f, kModifier},
        {"Key Up", "↑", "", "", 0, 1, "Up", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 1.0f}},
       0.0f},
      {{{"Key Escape", "ESC", "", "", 0, 12, "Escape", 1.0f, kModifier},
        {"Key 1", "1", "!", "ヌ", 0, 26, "1"},
        {"Key 2", "2", "\"", "フ", 0, 27, "2"},
        {"Key 3", "3", "#", "ア", 0, 23, "3"},
        {"Key 4", "4", "$", "ウ", 0, 17, "4"},
        {"Key 5", "5", "%", "エ", 0, 25, "5"},
        {"Key 6", "6", "&", "オ", 0, 18, "6"},
        {"Key 7", "7", "'", "ヤ", 0, 16, "7"},
        {"Key 8", "8", "(", "ユ", 0, 19, "8"},
        {"Key 9", "9", ")", "ヨ", 0, 28, "9"},
        {"Key 0", "0", "", "ワ", 0, 20, "0"},
        {"Key -", "-", "=", "ホ", 0, 22, "-"},
        {"Key ^", "^", "", "ヘ", 0, 21, "="},
        {"Key Yen", "¥", "", "ー", 0, 31, "\\"},
        {"Key Delete", "DEL", "", "", 0, 24, "Backspace", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Keypad 7", "7", "", "", 0, 29, "Keypad 7", 1.0f, kPlain},
        {"Keypad 8", "8", "", "", 0, 13, "Keypad 8", 1.0f, kPlain},
        {"Keypad 9", "9", "", "", 0, 14, "Keypad 9", 1.0f, kPlain},
        {"Keypad *", "*", "", "", 0, 15, "Keypad *", 1.0f, kPlain}},
       0.0f},
      {{{"Key Control", "CTRL", "", "", 0, 6, "Left Ctrl, Right Ctrl", 1.5f, kShift},
        {"Key Q", "Q", "", "タ", 1, 8, "Q"},
        {"Key W", "W", "", "テ", 1, 10, "W"},
        {"Key E", "E", "", "イ", 1, 11, "E"},
        {"Key R", "R", "", "ス", 1, 1, "R"},
        {"Key T", "T", "", "カ", 1, 9, "T"},
        {"Key Y", "Y", "", "ン", 1, 2, "Y"},
        {"Key U", "U", "", "ナ", 1, 0, "U"},
        {"Key I", "I", "", "ニ", 1, 3, "I"},
        {"Key O", "O", "", "ラ", 1, 12, "O"},
        {"Key P", "P", "", "セ", 1, 4, "P"},
        {"Key @", "@", "", "゛", 1, 6, "["},
        {"Key [", "[", "", "゜", 1, 5, "]"},
        {"Key Enter", "RETURN", "", "", 1, 15, "Return", 1.5f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Keypad 4", "4", "", "", 1, 23, "Keypad 4", 1.0f, kPlain},
        {"Keypad 5", "5", "", "", 1, 29, "Keypad 5", 1.0f, kPlain},
        {"Keypad 6", "6", "", "", 1, 30, "Keypad 6", 1.0f, kPlain},
        {"Keypad -", "-", "", "", 1, 31, "Keypad -", 1.0f, kPlain}},
       0.0f},
      {{{"Key Caps", "英小文字", "", "", 0, 9, "CapsLock", 1.75f, kModifier},
        {"Key A", "A", "", "チ", 1, 24, "A"},
        {"Key S", "S", "", "ト", 1, 26, "S"},
        {"Key D", "D", "", "シ", 1, 27, "D"},
        {"Key F", "F", "", "ハ", 1, 17, "F"},
        {"Key G", "G", "", "キ", 1, 25, "G"},
        {"Key H", "H", "", "ク", 1, 18, "H"},
        {"Key J", "J", "", "マ", 1, 16, "J"},
        {"Key K", "K", "", "ノ", 1, 19, "K"},
        {"Key L", "L", "", "リ", 1, 28, "L"},
        {"Key ;", ";", "+", "レ", 1, 20, ";"},
        {"Key :", ":", "*", "ケ", 1, 22, "'"},
        {"Key ]", "]", "", "ム", 1, 21, "`"},
        {"", "", "", "", -1, 0, "", 1.75f},
        {"Keypad 1", "1", "", "", 2, 7, "Keypad 1", 1.0f, kPlain},
        {"Keypad 2", "2", "", "", 2, 13, "Keypad 2", 1.0f, kPlain},
        {"Keypad 3", "3", "", "", 2, 14, "Keypad 3", 1.0f, kPlain},
        {"Keypad +", "+", "", "", 2, 15, "Keypad Plus", 1.0f, kPlain}},
       0.0f},
      {{{"Key Shift", "SHIFT", "", "", 0, 7, "Left Shift, Right Shift", 2.25f, kShift},
        {"Key Z", "Z", "", "ツ", 2, 8, "Z"},
        {"Key X", "X", "", "サ", 2, 10, "X"},
        {"Key C", "C", "", "ソ", 2, 11, "C"},
        {"Key V", "V", "", "ヒ", 2, 1, "V"},
        {"Key B", "B", "", "コ", 2, 9, "B"},
        {"Key N", "N", "", "ミ", 2, 2, "N"},
        {"Key M", "M", "", "モ", 2, 0, "M"},
        {"Key ,", ",", "<", "ネ", 2, 3, ","},
        {"Key .", ".", ">", "ル", 2, 12, "."},
        {"Key /", "/", "?", "メ", 2, 4, "/"},
        {"Key _", "_", "", "ロ", 2, 6, "End"},
        {"Key Kana", "カナ", "", "", 0, 10, "Right Alt", 1.75f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Keypad 0", "0", "", "", 1, 7, "Keypad 0", 1.0f, kPlain},
        {"Keypad .", ".", "", "", 1, 13, "Keypad .", 1.0f, kPlain},
        {"Keypad /", "/", "", "", 2, 5, "Keypad /", 1.0f, kPlain}},
       0.0f},
      {{{"Key Graph", "GRAPH", "", "", 0, 11, "Left Alt", 1.5f, kShift},
        {"Key Space", "SPACE", "", "", 0, 0, "Space", 8.0f, kPlain},
        {"", "", "", "", -1, 0, "", 2.0f},
        {"Key Left", "←", "", "", 0, 3, "Left", 1.0f, kModifier},
        {"Key Down", "↓", "", "", 0, 4, "Down", 1.0f, kModifier},
        {"Key Right", "→", "", "", 0, 5, "Right", 1.0f, kModifier}},
       2.5f},
  };
  return kRows;
}

} // namespace vitrine::cores::bml3
