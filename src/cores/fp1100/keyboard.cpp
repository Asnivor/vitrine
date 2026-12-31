// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The matrix is as MAME's driver has it (src/mame/casio/fp1100.cpp, BSD-3-Clause, Angelo Salese),
// the rows as a photograph shows them (docs/fp1100.md section 10).

#include "cores/fp1100/keyboard.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <string_view>

namespace vitrine::cores::fp1100 {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kShift = MatrixKey::kShift;
constexpr std::uint8_t kRed = MatrixKey::kModifier | MatrixKey::kAccent;

MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

} // namespace

// A Spanish FP-1000's legends, by what its ROM shows for each key: the third is what it gives where the Japanese
// machine has its kana. What that key itself says on it isn't known.
std::vector<MatrixRow> spanish_rows() {
  struct Legend {
    const char* control;
    const char* label;
    const char* shifted;
    const char* accent;
  };
  static constexpr Legend kLegends[] = {
      {"Key 1", "1", "!", ""},    {"Key 2", "2", "\"", ""}, {"Key 3", "3", "₧", ""},  {"Key 4", "4", "$", ""},
      {"Key 5", "5", "%", ""},    {"Key 6", "6", "&", ""},  {"Key 7", "7", "'", ""},  {"Key 8", "8", "(", ""},
      {"Key 9", "9", ")", ""},    {"Key 0", "0", "*", ""},  {"Key -", "-", "_", "°"}, {"Key ^", "=", "+", "£"},
      {"Key Yen", "¿", "¡", "¨"}, {"Key Q", "Q", "", "Â"},  {"Key W", "W", "", "Ê"},  {"Key E", "E", "", "Î"},
      {"Key R", "R", "", "Ô"},    {"Key T", "T", "", "Û"},  {"Key Y", "Y", "", "Ä"},  {"Key U", "U", "", "Ë"},
      {"Key I", "I", "", "Ï"},    {"Key O", "O", "", "Ö"},  {"Key P", "P", "", "Ü"},  {"Key @", "/", "?", "¡"},
      {"Key [", "º", "ª", "Ø"},   {"Key A", "A", "", "Á"},  {"Key S", "S", "", "É"},  {"Key D", "D", "", "Í"},
      {"Key F", "F", "", "Ó"},    {"Key G", "G", "", "Ú"},  {"Key H", "H", "", "À"},  {"Key J", "J", "", "È"},
      {"Key K", "K", "", "Ì"},    {"Key L", "L", "", "Ò"},  {"Key ;", "Ñ", "", "Ù"},  {"Key :", "'", "`", "Ñ"},
      {"Key ]", "¨", "^", "Æ"},   {"Key Z", "Z", "", "Ç"},  {"Key X", "X", "", "Ĳ"},  {"Key C", "C", "", "¤"},
      {"Key V", "V", "", "µ"},    {"Key B", "B", "", "ª"},  {"Key N", "N", "", "º"},  {"Key M", "M", "", "ƒ"},
      {"Key ,", ",", "<", "§"},   {"Key .", ".", ">", "β"}, {"Key /", ";", ":", "¿"}, {"Key _", "@", "ç", "Å"},
      {"Key Kana", "ÀÉ", "", ""},
  };
  auto rows = keyboard_rows();
  for (auto& row : rows) {
    for (auto& key : row.keys) {
      if (const auto* legend = std::ranges::find_if(
              kLegends, [&](const Legend& entry) { return std::string_view(entry.control) == key.control; });
          legend != std::end(kLegends)) {
        key.label = legend->label;
        key.shifted = legend->shifted;
        key.third = legend->accent;
      }
    }
  }
  return rows;
}

std::vector<MatrixRow> keyboard_rows() {
  return {{{gap(3.0f),
            {"Key PF0", "PF0", "", "", 2, 7, "F10", 1.0f, kAccent},
            {"Key PF1", "PF1", "", "", 3, 7, "F1", 1.0f, kAccent},
            {"Key PF2", "PF2", "", "", 4, 7, "F2", 1.0f, kAccent},
            {"Key PF3", "PF3", "", "", 5, 7, "F3", 1.0f, kAccent},
            {"Key PF4", "PF4", "", "", 6, 7, "F4", 1.0f, kAccent},
            gap(1.0f),
            {"Key PF5", "PF5", "", "", 7, 7, "F5", 1.0f, kAccent},
            {"Key PF6", "PF6", "", "", 8, 7, "F6", 1.0f, kAccent},
            {"Key PF7", "PF7", "", "", 9, 7, "F7", 1.0f, kAccent},
            {"Key PF8", "PF8", "", "", 10, 7, "F8", 1.0f, kAccent},
            {"Key PF9", "PF9", "", "", 11, 7, "F9", 1.0f, kAccent},
            gap(2.5f),
            {"Key Home", "HOME", "CLS", "", 9, 5, "Home", 1.0f, kModifier},
            {"Key Up", "↑", "", "", 8, 5, "Up", 1.0f, kModifier},
            {"Key Ins", "INS", "", "", 6, 5, "Insert", 1.0f, kModifier},
            {"Key Del", "DEL", "", "", 4, 5, "Delete", 1.0f, kModifier},
            {"Key Break", "BREAK", "", "", 1, 7, "End", 1.0f, kRed}}},
          {{gap(0.5f),
            {"Key Esc", "ESC", "", "", 2, 1, "`", 1.0f, kModifier},
            {"Key 1", "1", "!", "ヌ", 3, 1, "1"},
            {"Key 2", "2", "\"", "フ", 4, 1, "2"},
            {"Key 3", "3", "#", "ア", 5, 1, "3"},
            {"Key 4", "4", "$", "ウ", 6, 1, "4"},
            {"Key 5", "5", "%", "エ", 7, 1, "5"},
            {"Key 6", "6", "&", "オ", 8, 1, "6"},
            {"Key 7", "7", "'", "ヤ", 9, 1, "7"},
            {"Key 8", "8", "(", "ユ", 10, 1, "8"},
            {"Key 9", "9", ")", "ヨ", 11, 1, "9"},
            {"Key 0", "0", "", "ワ", 12, 1, "0"},
            {"Key -", "-", "=", "ホ", 12, 6, "-"},
            {"Key ^", "^", "~", "ヘ", 12, 2, "="},
            {"Key Yen", "¥", "|", "ー", 12, 5, "\\"},
            {"Key BS", "BS", "", "", 11, 5, "Backspace", 1.0f, kModifier},
            gap(1.0f),
            {"Key Left", "←", "", "", 10, 5, "Left", 1.0f, kModifier},
            {"Key Down", "↓", "", "", 7, 5, "Down", 1.0f, kModifier},
            {"Key Right", "→", "", "", 5, 5, "Right", 1.0f, kModifier},
            {"Key Keypad /", "/", "", "", 3, 5, "Keypad /", 1.0f, kModifier}}},
          {{gap(0.75f),
            {"Key Ctrl", "CTRL", "", "", 1, 1, "Left Ctrl, Right Ctrl", 1.0f, kShift},
            {"Key Q", "Q", "", "タ", 2, 3, "Q"},
            {"Key W", "W", "", "テ", 3, 3, "W"},
            {"Key E", "E", "", "イ", 4, 3, "E"},
            {"Key R", "R", "", "ス", 5, 3, "R"},
            {"Key T", "T", "", "カ", 6, 3, "T"},
            {"Key Y", "Y", "", "ン", 7, 3, "Y"},
            {"Key U", "U", "", "ナ", 8, 3, "U"},
            {"Key I", "I", "", "ニ", 9, 3, "I"},
            {"Key O", "O", "", "ラ", 10, 3, "O"},
            {"Key P", "P", "", "セ", 11, 3, "P"},
            {"Key @", "@", "`", "゛", 12, 4, "["},
            {"Key [", "[", "{", "゜", 11, 6, "]"},
            {"Key Return", "RETURN", "", "", 11, 2, "Return", 2.0f, kModifier},
            gap(0.75f),
            {"Key Keypad 7", "7", "", "", 10, 2, "Keypad 7"},
            {"Key Keypad 8", "8", "", "", 7, 2, "Keypad 8"},
            {"Key Keypad 9", "9", "", "", 6, 2, "Keypad 9"},
            {"Key Keypad *", "*", "", "", 2, 5, "Keypad *", 1.0f, kModifier},
            {"Key Stop", "STOP", "CONT", "", 12, 7, "PageDown", 1.0f, kModifier}}},
          {{gap(0.75f),
            {"Key Caps", "CAPS", "", "", 1, 3, "CapsLock", 1.0f, kModifier},
            {"Key A", "A", "", "チ", 2, 0, "A"},
            {"Key S", "S", "", "ト", 3, 0, "S"},
            {"Key D", "D", "", "シ", 4, 0, "D"},
            {"Key F", "F", "", "ハ", 5, 0, "F"},
            {"Key G", "G", "", "キ", 6, 0, "G"},
            {"Key H", "H", "", "ク", 7, 0, "H"},
            {"Key J", "J", "", "マ", 8, 0, "J"},
            {"Key K", "K", "", "ノ", 9, 0, "K"},
            {"Key L", "L", "", "リ", 10, 0, "L"},
            {"Key ;", ";", "+", "レ", 11, 0, ";"},
            {"Key :", ":", "*", "ケ", 12, 0, "'"},
            {"Key ]", "]", "}", "ム", 10, 6, "PageUp"},
            {"Key Graph", "GRAPH", "", "", 1, 2, "Left Alt", 1.0f, kShift},
            gap(1.75f),
            {"Key Keypad 4", "4", "", "", 9, 2, "Keypad 4"},
            {"Key Keypad 5", "5", "", "", 8, 2, "Keypad 5"},
            {"Key Keypad 6", "6", "", "", 5, 2, "Keypad 6"},
            {"Key Keypad -", "-", "", "", 2, 2, "Keypad -", 1.0f, kModifier}}},
          {{{"Key Shift", "SHIFT", "", "", 1, 0, "Left Shift, Right Shift", 2.25f, kShift},
            {"Key Z", "Z", "", "ツ", 2, 4, "Z"},
            {"Key X", "X", "", "サ", 3, 4, "X"},
            {"Key C", "C", "", "ソ", 4, 4, "C"},
            {"Key V", "V", "", "ヒ", 5, 4, "V"},
            {"Key B", "B", "", "コ", 6, 4, "B"},
            {"Key N", "N", "", "ミ", 7, 4, "N"},
            {"Key M", "M", "", "モ", 8, 4, "M"},
            {"Key ,", ",", "<", "ネ", 9, 4, ","},
            {"Key .", ".", ">", "ル", 10, 4, "."},
            {"Key /", "/", "?", "メ", 11, 4, "/"},
            {"Key _", "_", "", "ロ", 12, 3, "#"},
            {"Key Shift", "SHIFT", "", "", 1, 0, "", 2.5f, kShift},
            gap(0.75f),
            {"Key Keypad 1", "1", "", "", 9, 6, "Keypad 1"},
            {"Key Keypad 2", "2", "", "", 8, 6, "Keypad 2"},
            {"Key Keypad 3", "3", "", "", 4, 2, "Keypad 3"},
            {"Key Keypad +", "+", "", "", 3, 2, "Keypad +", 1.0f, kModifier},
            {"Key Enter", "ENTER", "", "", 2, 6, "Keypad Enter", 1.0f, kModifier}}},
          {{gap(3.0f),
            {"Key Kana", "カナ", "", "", 1, 4, "Right Alt", 1.0f, kModifier},
            {"Key Space", "", "", "", 6, 6, "Space", 8.25f},
            gap(3.25f),
            {"Key Keypad 0", "0", "", "", 7, 6, "Keypad 0", 2.0f},
            {"Key Keypad 000", "000", "", "", 5, 6, "Application"},
            {"Key Keypad .", ".", "", "", 4, 6, "Keypad ."},
            {"Key Keypad ,", ",", "", "", 3, 6, "Numlock", 1.0f, kModifier},
            {"Key Enter", "", "", "", 2, 6, "", 1.0f, kModifier}}}};
}

} // namespace vitrine::cores::fp1100
