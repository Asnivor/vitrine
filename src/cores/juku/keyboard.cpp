// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The contacts are documented by MAME's Juku driver (src/mame/ussr/juku.cpp, BSD-3-Clause, Dirk Best and Märt Põder);
// the rows and legends are the machine's, from a photograph of an E5101.

#include "cores/juku/keyboard.h"

#include <bit>

namespace vitrine::cores::juku {
namespace {

constexpr int kModifierLine = 16; // not a column: wired to the port by themselves
constexpr int kShiftBit = 6;
constexpr int kControlBit = 7;

// The bit of a key within its column: one for each of the keyboard's rows.
enum RowBit { kFunctionRow = 0, kLowerRow = 1, kBottomRow = 2, kUpperRow = 3, kDigitRow = 4, kMiddleRow = 5 };

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

const std::vector<MatrixRow>& rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key F1", "F1", "", "", 3, kFunctionRow, "Keypad 1", 1.0f, kModifier},
        {"Key F2", "F2", "", "", 5, kFunctionRow, "Keypad 2", 1.0f, kModifier},
        {"Key F3", "F3", "", "", 6, kFunctionRow, "Keypad 3", 1.0f, kModifier},
        {"Key F4", "F4", "", "", 2, kFunctionRow, "Keypad 4", 1.0f, kModifier},
        {"Key F5", "F5", "", "", 4, kFunctionRow, "Keypad 5", 1.0f, kModifier},
        {"Key F6", "F6", "", "", 0, kFunctionRow, "Keypad 6", 1.0f, kModifier},
        {"Key F7", "F7", "", "", 7, kFunctionRow, "Keypad 7", 1.0f, kModifier},
        {"Key F8", "F8", "", "", 14, kFunctionRow, "Keypad 8", 1.0f, kModifier}},
       1.0f},
      {{{"Key Escape", "ESC", "", "", 3, kDigitRow, "Keypad .", 1.0f, kModifier},
        {"Key 1", "1", "!", "", 5, kDigitRow, "1"},
        {"Key 2", "2", "\"", "", 1, kDigitRow, "2"},
        {"Key 3", "3", "#", "", 6, kDigitRow, "3"},
        {"Key 4", "4", "$", "", 2, kDigitRow, "4"},
        {"Key 5", "5", "%", "", 4, kDigitRow, "5"},
        {"Key 6", "6", "&", "", 0, kDigitRow, "6"},
        {"Key 7", "7", "'", "", 7, kDigitRow, "7"},
        {"Key 8", "8", "(", "", 14, kDigitRow, "8"},
        {"Key 9", "9", ")", "", 13, kDigitRow, "9"},
        {"Key 0", "0", "_", "", 12, kDigitRow, "0"},
        {"Key -", "-", "=", "", 11, kDigitRow, "-"},
        {"Key @", "@", "", "Ю", 10, kDigitRow, "="},
        {"Key \\", "\\", "^", "", 9, kDigitRow, "\\"},
        {"Key Erase", "ERASE", "", "", 8, kDigitRow, "Insert", 1.0f, kModifier}},
       0.25f},
      {{{"Key Tab", "TAB", "", "", 3, kUpperRow, "Tab", 2.0f, kModifier},
        {"Key Q", "Q", "", "Я", 5, kUpperRow, "Q"},
        {"Key W", "W", "", "В", 1, kUpperRow, "W"},
        {"Key E", "E", "", "Е", 6, kUpperRow, "E"},
        {"Key R", "R", "", "Р", 2, kUpperRow, "R"},
        {"Key T", "T", "", "Т", 4, kUpperRow, "T"},
        {"Key Y", "Y", "", "Ы", 0, kUpperRow, "Y"},
        {"Key U", "U", "", "У", 7, kUpperRow, "U"},
        {"Key I", "I", "", "И", 14, kUpperRow, "I"},
        {"Key O", "O", "", "О", 13, kUpperRow, "O"},
        {"Key P", "P", "", "П", 12, kUpperRow, "P"},
        {"Key Ü", "Ü", "", "Ч", 11, kUpperRow, "["},
        {"Key Õ", "Õ", "", "Щ", 10, kUpperRow, "]"},
        {"Key [", "[", "{", "", 9, kUpperRow, "PageUp"},
        {"Key ]", "]", "}", "", 8, kUpperRow, "PageDown"}},
       0.0f},
      {{{"Key Ctrl", "CTRL", "", "", kModifierLine, kControlBit, "Left Ctrl, Right Ctrl", 1.0f, kShift},
        {"Key Caps Lock", "CAPS\nLOCK", "", "", 3, kMiddleRow, "Caps Lock", 1.0f, kModifier},
        {"Key A", "A", "", "А", 5, kMiddleRow, "A"},
        {"Key S", "S", "", "С", 1, kMiddleRow, "S"},
        {"Key D", "D", "", "Д", 6, kMiddleRow, "D"},
        {"Key F", "F", "", "Ф", 2, kMiddleRow, "F"},
        {"Key G", "G", "", "Г", 4, kMiddleRow, "G"},
        {"Key H", "H", "", "Х", 0, kMiddleRow, "H"},
        {"Key J", "J", "", "Й", 7, kMiddleRow, "J"},
        {"Key K", "K", "", "К", 14, kMiddleRow, "K"},
        {"Key L", "L", "", "Л", 13, kMiddleRow, "L"},
        {"Key Ö", "Ö", "", "Э", 12, kMiddleRow, ";"},
        {"Key Ä", "Ä", "", "Ш", 11, kMiddleRow, "'"},
        {"Key :", ":", "*", "", 10, kMiddleRow, "`"},
        {"Key Enter", "RETURN", "", "", 8, kMiddleRow, "Return", 2.0f, kModifier}},
       0.5f},
      {{{"Key Shift", "SHIFT", "", "", kModifierLine, kShiftBit, "Left Shift, Right Shift", 2.0f, kShift},
        {"Key Z", "Z", "", "З", 5, kLowerRow, "Z"},
        {"Key X", "X", "", "Ь", 1, kLowerRow, "X"},
        {"Key C", "C", "", "Ц", 6, kLowerRow, "C"},
        {"Key V", "V", "", "Ж", 2, kLowerRow, "V"},
        {"Key B", "B", "", "Б", 4, kLowerRow, "B"},
        {"Key N", "N", "", "Н", 0, kLowerRow, "N"},
        {"Key M", "M", "", "М", 7, kLowerRow, "M"},
        {"Key ,", ",", "<", "", 14, kLowerRow, ","},
        {"Key .", ".", ">", "", 13, kLowerRow, "."},
        {"Key /", "/", "?", "", 12, kLowerRow, "/"},
        {"Key ;", ";", "+", "", 11, kLowerRow, "Home"},
        {"Key Shift", "SHIFT", "", "", kModifierLine, kShiftBit, "Left Shift, Right Shift", 2.0f, kShift}},
       1.0f},
      {{{"Key Lat Rus", "LAT\nRUS", "", "", 14, kBottomRow, "Right Alt", 1.0f, kModifier},
        {"Key Left", "←", "", "", 13, kBottomRow, "Left, Backspace", 1.0f, kModifier},
        {"Key Right", "→", "", "", 12, kBottomRow, "Right", 1.0f, kModifier},
        {"Key Space", "", "", "", 11, kBottomRow, "Space", 7.0f, kPlain},
        {"Key Up", "↑", "", "", 10, kBottomRow, "Up", 1.0f, kModifier},
        {"Key Down", "↓", "", "", 9, kBottomRow, "Down", 1.0f, kModifier},
        {"Key Delete", "DEL", "", "", 8, kBottomRow, "Delete", 1.0f, kModifier}},
       2.0f}};
  return kRows;
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller) : matrix_(controller, rows()) {}

std::uint8_t Keyboard::read(int column) const {
  constexpr int kNoKey = 0x0F;
  // The straps on the upper eight columns, as the machines from Baltijets have them.
  constexpr int kUpperStraps = 0x20;
  constexpr int kNoStraps = 0x30;
  const std::uint32_t keys = matrix_.line(static_cast<std::size_t>(column & 0x0F));
  int value = kNoKey;
  if (keys != 0) {
    const int highest = std::bit_width(keys) - 1;
    value = (7 - highest) << 1;
  }
  value |= column >= 8 ? kUpperStraps : kNoStraps;
  const int modifiers = static_cast<int>(matrix_.line(kModifierLine));
  return static_cast<std::uint8_t>(value | (~modifiers & 0xC0));
}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(rows()); }

} // namespace vitrine::cores::juku
