// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The contacts are those of the ROMs' key tables and, for the Pasopia 7, its circuit diagram; MAME's drivers
// (src/mame/toshiba/pasopia.h, BSD-3-Clause, Angelo Salese and AJR) have the same. The rows are from a small photograph
// of a Pasopia 7, on which the legends of CAPS, GRAPH, カナ, LABEL and 漢字 and of the keypad's right column can't be
// read: their places are a guess, as is the whole of the first Pasopia's arrangement.

#include "cores/pasopia/keyboard.h"

namespace vitrine::cores::pasopia {
namespace {

constexpr int kNoLine = -1;
constexpr int kColumnsInGroup = 4;
constexpr int kGroups = 3;

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;

MatrixKey gap(float width) { return {"", "", "", "", kNoLine, 0, "", width}; }

const std::vector<MatrixRow>& pasopia_rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key Stop", "STOP", "", "", 4, 3, "Escape", 1.0f, kModifier},
        {"Key Copy", "COPY", "", "", 4, 2, "PageUp", 1.0f, kModifier},
        gap(0.4f),
        {"Key PF1", "PF1", "", "", 5, 0, "F1", 1.2f, kModifier},
        {"Key PF2", "PF2", "", "", 5, 1, "F2", 1.2f, kModifier},
        {"Key PF3", "PF3", "", "", 5, 2, "F3", 1.2f, kModifier},
        {"Key PF4", "PF4", "", "", 5, 3, "F4", 1.2f, kModifier},
        {"Key PF5", "PF5", "", "", 5, 4, "F5", 1.2f, kModifier},
        {"Key PF6", "PF6", "", "", 5, 5, "F6", 1.2f, kModifier},
        {"Key PF7", "PF7", "", "", 5, 6, "F7", 1.2f, kModifier},
        {"Key PF8", "PF8", "", "", 5, 7, "F8", 1.2f, kModifier},
        gap(0.4f),
        {"Key Label", "LABEL", "", "", 4, 0, "End", 1.0f, kModifier},
        {"Key Kanji", "漢字", "", "", 4, 1, "Right Alt", 1.0f, kModifier},
        {"Key Home/Cls", "HOME", "", "", 2, 5, "Home", 1.0f, kModifier},
        gap(0.6f),
        {"Key Left", "←", "", "", 4, 5, "Left", 1.0f, kModifier},
        {"Key Right", "→", "", "", 3, 0, "Right", 1.0f, kModifier},
        {"Key Up", "↑", "", "", 2, 4, "Up", 1.0f, kModifier},
        {"Key Down", "↓", "", "", 2, 3, "Down", 1.0f, kModifier}},
       0.0f},
      {{{"Key 1", "1", "!", "ヌ", 6, 0, "1"},
        {"Key 2", "2", "\"", "フ", 7, 0, "2"},
        {"Key 3", "3", "#", "ア", 7, 1, "3"},
        {"Key 4", "4", "$", "ウ", 6, 2, "4"},
        {"Key 5", "5", "%", "エ", 8, 1, "5"},
        {"Key 6", "6", "&", "オ", 8, 2, "6"},
        {"Key 7", "7", "'", "ヤ", 7, 5, "7"},
        {"Key 8", "8", "(", "ユ", 7, 2, "8"},
        {"Key 9", "9", ")", "ヨ", 8, 5, "9"},
        {"Key 0", "0", "", "ワ", 6, 1, "0"},
        {"Key -", "-", "=", "ホ", 8, 0, "-"},
        {"Key ^", "^", "~", "ヘ", 6, 6, "="},
        {"Key ¥", "¥", "|", "ー", 6, 7, "PageDown"},
        {"Key Del", "DEL", "", "", 3, 2, "Backspace, Delete", 1.0f, kModifier},
        gap(1.2f),
        {"Key Keypad 7", "7", "", "", 1, 7, "Keypad 7", 1.0f, kAccent},
        {"Key Keypad 8", "8", "", "", 2, 0, "Keypad 8", 1.0f, kAccent},
        {"Key Keypad 9", "9", "", "", 2, 1, "Keypad 9", 1.0f, kAccent},
        {"Key Keypad -", "-", "", "", 2, 2, "Keypad -", 1.0f, kAccent}},
       0.0f},
      {{{"Key Tab", "TAB", "", "", 3, 3, "Tab", 1.5f, kModifier},
        {"Key Q", "Q", "", "タ", 9, 0, "Q"},
        {"Key W", "W", "", "テ", 9, 1, "W"},
        {"Key E", "E", "", "イ", 9, 2, "E"},
        {"Key R", "R", "", "ス", 6, 3, "R"},
        {"Key T", "T", "", "カ", 7, 3, "T"},
        {"Key Y", "Y", "", "ン", 6, 4, "Y"},
        {"Key U", "U", "", "ナ", 7, 4, "U"},
        {"Key I", "I", "", "ニ", 9, 5, "I"},
        {"Key O", "O", "", "ラ", 9, 6, "O"},
        {"Key P", "P", "", "セ", 9, 7, "P"},
        {"Key @", "@", "`", "゛", 7, 6, "["},
        {"Key [", "[", "{", "゜", 7, 7, "]"},
        {"Key Enter", "RETURN", "", "", 2, 7, "Return", 1.7f, kModifier},
        gap(1.0f),
        {"Key Keypad 4", "4", "", "", 1, 4, "Keypad 4", 1.0f, kAccent},
        {"Key Keypad 5", "5", "", "", 1, 5, "Keypad 5", 1.0f, kAccent},
        {"Key Keypad 6", "6", "", "", 1, 6, "Keypad 6", 1.0f, kAccent},
        {"Key Ins", "INS", "", "", 4, 4, "Insert", 1.0f, kModifier}},
       0.0f},
      {{{"Key Ctrl", "CTRL", "", "", 0, 4, "Left Ctrl", 1.8f, MatrixKey::kSticky},
        {"Key A", "A", "", "チ", 10, 0, "A"},
        {"Key S", "S", "", "ト", 10, 1, "S"},
        {"Key D", "D", "", "シ", 10, 2, "D"},
        {"Key F", "F", "", "ハ", 8, 3, "F"},
        {"Key G", "G", "", "キ", 9, 3, "G"},
        {"Key H", "H", "", "ク", 8, 4, "H"},
        {"Key J", "J", "", "マ", 9, 4, "J"},
        {"Key K", "K", "", "ノ", 10, 5, "K"},
        {"Key L", "L", "", "リ", 10, 6, "L"},
        {"Key ;", ";", "+", "レ", 10, 7, ";"},
        {"Key :", ":", "*", "ケ", 8, 6, "'"},
        {"Key ]", "]", "}", "ム", 8, 7, "\\"},
        gap(2.4f),
        {"Key Keypad 1", "1", "", "", 1, 1, "Keypad 1", 1.0f, kAccent},
        {"Key Keypad 2", "2", "", "", 1, 2, "Keypad 2", 1.0f, kAccent},
        {"Key Keypad 3", "3", "", "", 1, 3, "Keypad 3", 1.0f, kAccent},
        {"Key Esc", "ESC", "", "", 3, 1, "Keypad *", 1.0f, kModifier}},
       0.0f},
      {{{"Key Shift", "SHIFT", "", "", 0, 1, "Left Shift, Right Shift", 2.3f, MatrixKey::kShift},
        {"Key Z", "Z", "", "ツ", 11, 0, "Z"},
        {"Key X", "X", "", "サ", 11, 1, "X"},
        {"Key C", "C", "", "ソ", 11, 2, "C"},
        {"Key V", "V", "", "ヒ", 10, 3, "V"},
        {"Key B", "B", "", "コ", 11, 3, "B"},
        {"Key N", "N", "", "ミ", 10, 4, "N"},
        {"Key M", "M", "", "モ", 11, 4, "M"},
        {"Key ,", ",", "<", "ネ", 11, 5, ","},
        {"Key .", ".", ">", "ル", 11, 6, "."},
        {"Key /", "/", "?", "メ", 11, 7, "/"},
        {"Key _", "_", "", "ロ", 6, 5, "NonUSBackslash"},
        {"Key Shift", "SHIFT", "", "", 0, 1, "Left Shift, Right Shift", 1.7f, MatrixKey::kShift},
        gap(1.2f),
        {"Key Keypad 0", "0", "", "", 1, 0, "Keypad 0", 1.0f, kAccent},
        {"Key Keypad .", ".", "", "", 2, 6, "Keypad .", 1.0f, kAccent},
        {"Key Enter", "RETURN", "", "", 2, 7, "Return", 2.0f, kAccent}},
       0.0f},
      {{{"Key Caps", "CAPS", "", "", 0, 2, "CapsLock", 1.5f, kModifier},
        {"Key Graph", "GRAPH", "", "", 0, 0, "Left Alt", 1.5f, MatrixKey::kSticky},
        {"Key Kana", "カナ", "", "", 0, 5, "Right Ctrl", 1.5f, kModifier},
        {"Key Space", "", "", "", 4, 7, "Space", 7.0f}},
       1.5f},
  };
  return kRows;
}

const std::vector<MatrixRow>& pasopia7_rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key Stop", "STOP", "", "", 4, 3, "Escape", 1.0f, kModifier},
        {"Key Copy", "COPY", "", "", 4, 2, "PageUp", 1.0f, kModifier},
        gap(0.4f),
        {"Key PF1", "PF1", "", "", 5, 0, "F1", 1.2f, kModifier},
        {"Key PF2", "PF2", "", "", 5, 1, "F2", 1.2f, kModifier},
        {"Key PF3", "PF3", "", "", 5, 2, "F3", 1.2f, kModifier},
        {"Key PF4", "PF4", "", "", 5, 3, "F4", 1.2f, kModifier},
        {"Key PF5", "PF5", "", "", 5, 4, "F5", 1.2f, kModifier},
        {"Key PF6", "PF6", "", "", 5, 5, "F6", 1.2f, kModifier},
        {"Key PF7", "PF7", "", "", 5, 6, "F7", 1.2f, kModifier},
        {"Key PF8", "PF8", "", "", 5, 7, "F8", 1.2f, kModifier},
        gap(0.4f),
        {"Key Label", "LABEL", "", "", 3, 1, "End", 1.0f, kModifier},
        {"Key Kanji", "漢字", "", "", 4, 1, "Right Alt", 1.0f, kModifier},
        {"Key Home/Cls", "HOME", "", "", 4, 0, "Home", 1.0f, kModifier},
        gap(0.6f),
        {"Key Left", "←", "", "", 4, 4, "Left", 1.0f, kModifier},
        {"Key Right", "→", "", "", 3, 0, "Right", 1.0f, kModifier},
        {"Key Up/Down", "↑↓", "", "", 4, 5, "Up, Down", 1.0f, kModifier},
        {"Key Keypad /", "/", "", "", 2, 6, "Keypad /", 1.0f, kAccent}},
       0.0f},
      {{{"Key 1", "1", "!", "ヌ", 6, 0, "1"},
        {"Key 2", "2", "\"", "フ", 7, 0, "2"},
        {"Key 3", "3", "#", "ア", 7, 1, "3"},
        {"Key 4", "4", "$", "ウ", 6, 2, "4"},
        {"Key 5", "5", "%", "エ", 8, 1, "5"},
        {"Key 6", "6", "&", "オ", 8, 2, "6"},
        {"Key 7", "7", "'", "ヤ", 7, 5, "7"},
        {"Key 8", "8", "(", "ユ", 7, 2, "8"},
        {"Key 9", "9", ")", "ヨ", 8, 5, "9"},
        {"Key 0", "0", "", "ワ", 6, 1, "0"},
        {"Key -", "-", "=", "ホ", 8, 0, "-"},
        {"Key ^", "^", "~", "ヘ", 6, 6, "="},
        {"Key ¥", "¥", "|", "ー", 6, 7, "PageDown"},
        {"Key Ins/Del", "DEL", "", "", 3, 2, "Backspace, Delete", 1.0f, kModifier},
        gap(1.2f),
        {"Key Keypad 7", "7", "", "", 1, 7, "Keypad 7", 1.0f, kAccent},
        {"Key Keypad 8", "8", "", "", 2, 0, "Keypad 8", 1.0f, kAccent},
        {"Key Keypad 9", "9", "", "", 2, 1, "Keypad 9", 1.0f, kAccent},
        {"Key Keypad *", "*", "", "", 2, 4, "Keypad *", 1.0f, kAccent}},
       0.0f},
      {{{"Key Tab/Esc", "TAB", "", "", 3, 3, "Tab", 1.5f, kModifier},
        {"Key Q", "Q", "", "タ", 9, 0, "Q"},
        {"Key W", "W", "", "テ", 9, 1, "W"},
        {"Key E", "E", "", "イ", 9, 2, "E"},
        {"Key R", "R", "", "ス", 6, 3, "R"},
        {"Key T", "T", "", "カ", 7, 3, "T"},
        {"Key Y", "Y", "", "ン", 6, 4, "Y"},
        {"Key U", "U", "", "ナ", 7, 4, "U"},
        {"Key I", "I", "", "ニ", 9, 5, "I"},
        {"Key O", "O", "", "ラ", 9, 6, "O"},
        {"Key P", "P", "", "セ", 9, 7, "P"},
        {"Key @", "@", "`", "゛", 7, 6, "["},
        {"Key [", "[", "{", "゜", 7, 7, "]"},
        {"Key Enter", "RETURN", "", "", 2, 7, "Return", 1.7f, kModifier},
        gap(1.0f),
        {"Key Keypad 4", "4", "", "", 1, 4, "Keypad 4", 1.0f, kAccent},
        {"Key Keypad 5", "5", "", "", 1, 5, "Keypad 5", 1.0f, kAccent},
        {"Key Keypad 6", "6", "", "", 1, 6, "Keypad 6", 1.0f, kAccent},
        {"Key Keypad -", "-", "", "", 2, 2, "Keypad -", 1.0f, kAccent}},
       0.0f},
      {{{"Key Ctrl", "CTRL", "", "", 0, 4, "Left Ctrl", 1.8f, MatrixKey::kSticky},
        {"Key A", "A", "", "チ", 10, 0, "A"},
        {"Key S", "S", "", "ト", 10, 1, "S"},
        {"Key D", "D", "", "シ", 10, 2, "D"},
        {"Key F", "F", "", "ハ", 8, 3, "F"},
        {"Key G", "G", "", "キ", 9, 3, "G"},
        {"Key H", "H", "", "ク", 8, 4, "H"},
        {"Key J", "J", "", "マ", 9, 4, "J"},
        {"Key K", "K", "", "ノ", 10, 5, "K"},
        {"Key L", "L", "", "リ", 10, 6, "L"},
        {"Key ;", ";", "+", "レ", 10, 7, ";"},
        {"Key :", ":", "*", "ケ", 8, 6, "'"},
        {"Key ]", "]", "}", "ム", 8, 7, "\\"},
        gap(2.4f),
        {"Key Keypad 1", "1", "", "", 1, 1, "Keypad 1", 1.0f, kAccent},
        {"Key Keypad 2", "2", "", "", 1, 2, "Keypad 2", 1.0f, kAccent},
        {"Key Keypad 3", "3", "", "", 1, 3, "Keypad 3", 1.0f, kAccent},
        {"Key Keypad +", "+", "", "", 2, 3, "Keypad +", 1.0f, kAccent}},
       0.0f},
      {{{"Key Shift", "SHIFT", "", "", 0, 1, "Left Shift, Right Shift", 2.3f, MatrixKey::kShift},
        {"Key Z", "Z", "", "ツ", 11, 0, "Z"},
        {"Key X", "X", "", "サ", 11, 1, "X"},
        {"Key C", "C", "", "ソ", 11, 2, "C"},
        {"Key V", "V", "", "ヒ", 10, 3, "V"},
        {"Key B", "B", "", "コ", 11, 3, "B"},
        {"Key N", "N", "", "ミ", 10, 4, "N"},
        {"Key M", "M", "", "モ", 11, 4, "M"},
        {"Key ,", ",", "<", "ネ", 11, 5, ","},
        {"Key .", ".", ">", "ル", 11, 6, "."},
        {"Key /", "/", "?", "メ", 11, 7, "/"},
        {"Key _", "=", "_", "ロ", 6, 5, "NonUSBackslash"},
        {"Key Shift", "SHIFT", "", "", 0, 1, "Left Shift, Right Shift", 1.7f, MatrixKey::kShift},
        gap(1.2f),
        {"Key Keypad 0", "0", "", "", 1, 0, "Keypad 0", 1.0f, kAccent},
        {"Key Keypad .", ".", "", "", 2, 5, "Keypad .", 1.0f, kAccent},
        {"Key Enter", "RETURN", "", "", 2, 7, "Return", 2.0f, kAccent}},
       0.0f},
      {{{"Key Caps", "CAPS", "", "", 0, 2, "CapsLock", 1.5f, kModifier},
        {"Key Graph", "GRAPH", "", "", 0, 0, "Left Alt", 1.5f, MatrixKey::kSticky},
        {"Key Kana", "カナ", "", "", 0, 5, "Right Ctrl", 1.5f, kModifier},
        {"Key Space", "", "", "", 4, 7, "Space", 7.0f}},
       1.5f},
  };
  return kRows;
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, bool seven)
    : matrix_(controller, seven ? pasopia7_rows() : pasopia_rows()) {}

std::uint8_t Keyboard::rows(std::uint8_t select) const {
  std::uint32_t closed = 0;
  for (int column = 0; column < kColumnsInGroup; ++column) {
    if (((select >> column) & 1) == 0) {
      continue;
    }
    for (int group = 0; group < kGroups; ++group) {
      if (((select >> (kColumnsInGroup + group)) & 1) != 0) {
        closed |= matrix_.line(static_cast<std::size_t>(group * kColumnsInGroup + column));
      }
    }
  }
  return static_cast<std::uint8_t>(~closed & 0xFFu);
}

std::map<std::string, std::string> Keyboard::bindings() {
  auto all = MatrixKeyboard::bindings(pasopia7_rows());
  all.merge(MatrixKeyboard::bindings(pasopia_rows()));
  return all;
}

} // namespace vitrine::cores::pasopia
