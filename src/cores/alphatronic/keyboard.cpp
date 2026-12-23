// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The places in the matrix are those of the monitor ROM's own tables, one for each country's keyboard; the rows are
// those of a German machine and of an American one (sold as the Royal alphaTronic PC) in photographs.

#include "cores/alphatronic/keyboard.h"

#include <utility>

namespace vitrine::cores::alphatronic {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kShift = MatrixKey::kShift;

constexpr MatrixKey gap(float width) {
  MatrixKey key;
  key.width = width;
  return key;
}

// The keys whose legends depend on the country.
struct CountryKeys {
  MatrixKey two, three, six, seven, zero, minus, caret, y, at, bracket_left, semicolon, colon, bracket_right, backslash,
      z, comma, period, slash;
};

constexpr CountryKeys kAmerican = {
    .two = {"Key 2", "2", "\"", "", 6, 2, "2"},
    .three = {"Key 3", "3", "#", "", 6, 3, "3"},
    .six = {"Key 6", "6", "&", "", 6, 6, "6"},
    .seven = {"Key 7", "7", "'", "", 6, 7, "7"},
    .zero = {"Key 0", "0", "_", "", 6, 0, "0"},
    .minus = {"Key -", "-", "=", "", 7, 2, "-"},
    .caret = {"Key ^", "^", "~", "", 7, 3, "="},
    .y = {"Key Y", "Y", "", "", 5, 1, "Y"},
    .at = {"Key @", "@", "`", "", 7, 4, "["},
    .bracket_left = {"Key [", "[", "{", "", 7, 5, "]"},
    .semicolon = {"Key ;", ";", "+", "", 8, 7, ";"},
    .colon = {"Key :", ":", "*", "", 7, 7, "'"},
    .bracket_right = {"Key ]", "]", "}", "", 7, 6, "\\"},
    .backslash = {"Key \\", "\\", "|", "", 8, 3, "NonUSBackslash"},
    .z = {"Key Z", "Z", "", "", 5, 2, "Z"},
    .comma = {"Key ,", ",", "<", "", 8, 4, ","},
    .period = {"Key .", ".", ">", "", 8, 5, "."},
    .slash = {"Key /", "/", "?", "", 8, 6, "/"},
};
constexpr CountryKeys kGerman = {
    .two = {"Key 2", "2", "\"", "", 6, 2, "2"},
    .three = {"Key 3", "3", "§", "", 6, 3, "3"},
    .six = {"Key 6", "6", "&", "", 6, 6, "6"},
    .seven = {"Key 7", "7", "/", "", 6, 7, "7"},
    .zero = {"Key 0", "0", "=", "", 6, 0, "0"},
    .minus = {"Key ß", "ß", "?", "", 7, 2, "="},
    .caret = {"Key ´", "´", "`", "", 7, 3, "`"},
    .y = {"Key Z", "Z", "", "", 5, 1, "Z"},
    .at = {"Key Ü", "Ü", "", "", 7, 4, "["},
    .bracket_left = {"Key +", "+", "*", "", 7, 5, "]"},
    .semicolon = {"Key Ö", "Ö", "", "", 8, 7, ";"},
    .colon = {"Key Ä", "Ä", "", "", 7, 7, "'"},
    .bracket_right = {"Key #", "#", "^", "", 7, 6, "\\"},
    .backslash = {"Key <", "<", ">", "", 8, 3, "NonUSBackslash"},
    .z = {"Key Y", "Y", "", "", 5, 2, "Y"},
    .comma = {"Key ,", ",", ";", "", 8, 4, ","},
    .period = {"Key .", ".", ":", "", 8, 5, "."},
    .slash = {"Key -", "-", "_", "", 8, 6, "-"},
};

std::vector<MatrixRow> rows_with(const CountryKeys& country) {
  return {
      {{gap(9.9f),
        {"Key F1", "F1", "", "", 11, 7, "Right Alt+F1", 1.0f, kModifier},
        {"Key F2", "F2", "", "", 11, 6, "Right Alt+F2", 1.0f, kModifier},
        {"Key F3", "F3", "", "", 11, 5, "Right Alt+F3", 1.0f, kModifier},
        {"Key F4", "F4", "", "", 11, 4, "Right Alt+F4", 1.0f, kModifier},
        {"Key F5", "F5", "", "", 11, 3, "Right Alt+F5", 1.0f, kModifier},
        {"Key F6", "F6", "", "", 11, 2, "Right Alt+F6", 1.0f, kModifier},
        gap(0.5f),
        {"Key Keypad +", "+", "×", "", 1, 4, "Keypad Plus"},
        {"Key Keypad -", "-", "÷", "", 1, 5, "Keypad -"},
        {"Key Keypad =", "=", "", "", 1, 6, "Keypad *"}},
       0.0f},
      {{{"Key Esc", "ESC", "", "", 9, 7, "Escape", 1.0f, kModifier},
        {"Key 1", "1", "!", "", 6, 1, "1"},
        country.two,
        country.three,
        {"Key 4", "4", "$", "", 6, 4, "4"},
        {"Key 5", "5", "%", "", 6, 5, "5"},
        country.six,
        country.seven,
        {"Key 8", "8", "(", "", 7, 0, "8"},
        {"Key 9", "9", ")", "", 7, 1, "9"},
        country.zero,
        country.minus,
        country.caret,
        {"Key Break", "BREAK", "", "", 10, 7, "End", 1.4f, kModifier},
        {"Key Graph", "GRAPH", "", "", 10, 5, "PageUp", 1.0f, kModifier},
        gap(0.5f),
        {"Key Keypad 7", "7", "", "", 0, 7, "Keypad 7"},
        {"Key Keypad 8", "8", "", "", 1, 0, "Keypad 8"},
        {"Key Keypad 9", "9", "", "", 1, 1, "Keypad 9"}},
       0.5f},
      {{{"Key Ctrl", "CTRL", "", "", 9, 6, "Left Ctrl, Right Ctrl", 1.0f, kShift},
        {"Key Q", "Q", "", "", 4, 1, "Q"},
        {"Key W", "W", "", "", 4, 7, "W"},
        {"Key E", "E", "", "", 2, 5, "E"},
        {"Key R", "R", "", "", 4, 2, "R"},
        {"Key T", "T", "", "", 4, 4, "T"},
        country.y,
        {"Key U", "U", "", "", 4, 5, "U"},
        {"Key I", "I", "", "", 3, 1, "I"},
        {"Key O", "O", "", "", 3, 7, "O"},
        {"Key P", "P", "", "", 4, 0, "P"},
        country.at,
        country.bracket_left,
        {"Key Clear Home", "CLEAR HOME", "", "", 10, 6, "Home", 1.0f, kModifier},
        {"Key Return", "RETURN", "", "", 10, 4, "Return, Keypad Enter", 1.4f, kModifier},
        gap(0.5f),
        {"Key Keypad 4", "4", "", "", 0, 4, "Keypad 4"},
        {"Key Keypad 5", "5", "", "", 0, 5, "Keypad 5"},
        {"Key Keypad 6", "6", "", "", 0, 6, "Keypad 6"}},
       0.5f},
      {{{"Key Lock", "LOCK", "", "", 9, 5, "Caps Lock", 1.0f, kModifier},
        {"Key A", "A", "", "", 2, 1, "A"},
        {"Key S", "S", "", "", 4, 3, "S"},
        {"Key D", "D", "", "", 2, 4, "D"},
        {"Key F", "F", "", "", 2, 6, "F"},
        {"Key G", "G", "", "", 2, 7, "G"},
        {"Key H", "H", "", "", 3, 0, "H"},
        {"Key J", "J", "", "", 3, 2, "J"},
        {"Key K", "K", "", "", 3, 3, "K"},
        {"Key L", "L", "", "", 3, 4, "L"},
        country.semicolon,
        country.colon,
        country.bracket_right,
        gap(2.15f),
        gap(0.5f),
        {"Key Keypad 1", "1", "", "", 0, 1, "Keypad 1"},
        {"Key Keypad 2", "2", "", "", 0, 2, "Keypad 2"},
        {"Key Keypad 3", "3", "", "", 0, 3, "Keypad 3"}},
       0.75f},
      {{{"Key Shift", "SHIFT", "", "", 10, 2, "Left Shift, Right Shift", 1.3f, kShift},
        country.backslash,
        country.z,
        {"Key X", "X", "", "", 5, 0, "X"},
        {"Key C", "C", "", "", 2, 3, "C"},
        {"Key V", "V", "", "", 4, 6, "V"},
        {"Key B", "B", "", "", 2, 2, "B"},
        {"Key N", "N", "", "", 3, 6, "N"},
        {"Key M", "M", "", "", 3, 5, "M"},
        country.comma,
        country.period,
        country.slash,
        {"Key Shift", "SHIFT", "", "", 10, 2, "", 1.7f, kShift},
        {"Key Tab", "TAB", "", "", 10, 3, "Tab", 1.4f, kModifier},
        gap(0.5f),
        {"Key Keypad 0", "0", "", "", 0, 0, "Keypad 0", 2.0f},
        {"Key Return", "ENTER", "", "", 10, 4, "", 1.0f, kModifier}},
       0.0f},
      {{{"Key ©", "©", "", "", 9, 4, "PageDown", 1.0f, kModifier},
        {"Key Up", "↑", "", "", 9, 3, "Up", 1.0f, kAccent},
        {"Key Left", "←", "", "", 9, 2, "Left", 1.0f, kAccent},
        {"Key Space", "", "", "", 8, 2, "Space", 6.0f},
        {"Key Right", "→", "", "", 9, 1, "Right", 1.0f, kAccent},
        {"Key Down", "↓", "", "", 9, 0, "Down", 1.0f, kAccent},
        {"Key Ins Del", "INS DEL", "", "", 10, 1, "Backspace, Delete", 1.4f, kModifier},
        gap(2.0f),
        gap(0.5f),
        {"Key Keypad .", ".", "", "", 1, 2, "Keypad ."}},
       1.0f},
  };
}

} // namespace

const std::vector<MatrixRow>& keyboard_rows(bool german) {
  static const std::vector<MatrixRow> kRows = rows_with(kAmerican);
  static const std::vector<MatrixRow> kGermanRows = rows_with(kGerman);
  return german ? kGermanRows : kRows;
}

std::map<std::string, std::string> keyboard_bindings() {
  auto bindings = MatrixKeyboard::bindings(keyboard_rows(false));
  bindings.merge(MatrixKeyboard::bindings(keyboard_rows(true)));
  return bindings;
}

} // namespace vitrine::cores::alphatronic
