// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The contacts are documented by MAME's Lviv driver (src/mame/ussr/lviv.cpp, BSD-3-Clause, Krzysztof Strzecha); the
// rows and legends are the machine's, from photographs.

#include "cores/lviv/keyboard.h"

#include <cstddef>

namespace vitrine::cores::lviv {
namespace {

constexpr int kMainLines = 8;
constexpr int kFunctionLines = 4;
constexpr int kFunctionShift = 4; // the function lines' inputs are the port's upper half

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;

MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

const std::vector<MatrixRow>& rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key Clear", "СТР", "", "", 4, 0, "Delete", 1.0f, kModifier},
        {"Key G Screen", "G", "", "", 4, 1, "Keypad 7"},
        {"Key B Screen", "B", "", "", 4, 2, "Keypad 8"},
        {"Key R Screen", "R", "", "", 8, 7, "Keypad 9"},
        {"Key Sound", "♪", "", "", 8, 6, "Keypad *"},
        {"Key CD", "CD", "", "", 9, 4, "Keypad -"},
        {"Key Printer", "ПЧ", "", "", 8, 4, "Keypad +"},
        {"Key Scroll", "П/Д", "", "", 8, 5, "Keypad /"},
        {"Key F0", "F0", "", "", 9, 5, "Keypad 0", 1.0f, kAccent},
        {"Key F1", "F1", "ЧМЛ", "", 9, 6, "Keypad 1"},
        {"Key F2", "F2", "ЗМЛ", "", 9, 7, "Keypad 2"},
        {"Key F3", "F3", "BS", "", 10, 7, "Keypad 3"},
        {"Key F4", "F4", "ED", "", 10, 6, "Keypad 4"},
        {"Key F5", "F5", "AS", "", 10, 5, "Keypad 5"}},
       0.25f},
      {{{"Key ;", ";", "+", "", 6, 0, ";"},
        {"Key 1", "1", "!", "", 4, 7, "1"},
        {"Key 2", "2", "\"", "", 4, 6, "2"},
        {"Key 3", "3", "#", "", 4, 5, "3"},
        {"Key 4", "4", "¤", "", 4, 4, "4"},
        {"Key 5", "5", "%", "", 4, 3, "5"},
        {"Key 6", "6", "&", "", 0, 0, "6"},
        {"Key 7", "7", "'", "", 0, 1, "7"},
        {"Key 8", "8", "(", "", 0, 2, "8"},
        {"Key 9", "9", ")", "", 0, 7, "9"},
        {"Key 0", "0", "", "", 0, 6, "0"},
        {"Key -", "-", "=", "", 0, 5, "-"},
        {"Key Tab Set", "ТАБ", "", "", 0, 4, "Insert", 1.0f, kModifier},
        {"Key Tab", "ГТ", "", "", 0, 3, "Tab", 1.0f, kModifier},
        gap(1.6f),
        {"Key Home", "↖", "", "", 10, 4, "Home"}},
       0.0f},
      {{{"Key J", "J", "", "Й", 5, 2, "J"},
        {"Key C", "C", "", "Ц", 5, 7, "C"},
        {"Key U", "U", "", "У", 5, 6, "U"},
        {"Key K", "K", "", "К", 5, 5, "K"},
        {"Key E", "E", "", "Е", 5, 4, "E"},
        {"Key N", "N", "", "Н", 5, 3, "N"},
        {"Key G", "G", "", "Г", 1, 0, "G"},
        {"Key [", "[", "", "Ш", 1, 1, "["},
        {"Key ]", "]", "", "Щ", 1, 2, "]"},
        {"Key Z", "Z", "", "З", 1, 7, "Z"},
        {"Key H", "H", "", "Х", 1, 6, "H"},
        {"Key :", ":", "*", "", 1, 5, "'"},
        {"Key Line Feed", "ПС", "", "", 1, 4, "End", 1.0f, kModifier},
        {"Key Enter", "ВК", "", "", 1, 3, "Return", 1.0f, kModifier},
        gap(1.1f),
        {"Key Up", "↑", "", "", 11, 5, "Up"}},
       0.5f},
      {{{"Key Ctrl", "СУ", "", "", 6, 2, "Left Ctrl, Right Ctrl", 1.0f, MatrixKey::kShift},
        {"Key F", "F", "", "Ф", 6, 7, "F"},
        {"Key Y", "Y", "", "Ы", 6, 6, "Y"},
        {"Key W", "W", "", "В", 6, 5, "W"},
        {"Key A", "A", "", "А", 6, 4, "A"},
        {"Key P", "P", "", "П", 6, 3, "P"},
        {"Key R", "R", "", "Р", 2, 0, "R"},
        {"Key O", "O", "", "О", 2, 1, "O"},
        {"Key L", "L", "", "Л", 2, 2, "L"},
        {"Key D", "D", "", "Д", 2, 7, "D"},
        {"Key V", "V", "", "Ж", 2, 6, "V"},
        {"Key \\", "\\", "", "Э", 2, 5, "\\"},
        {"Key .", ".", ">", "", 2, 4, "."},
        {"Key Backspace", "ЗБ", "", "", 2, 3, "Backspace", 1.0f, kModifier},
        gap(1.1f),
        {"Key Left", "←", "", "", 11, 6, "Left"},
        {"Key Right", "→", "", "", 11, 4, "Right"}},
       0.0f},
      {{{"Key Shift", "НР", "", "", 7, 0, "Left Shift, Right Shift", 1.0f, MatrixKey::kShift},
        {"Key Q", "Q", "", "Я", 7, 1, "Q"},
        {"Key ^", "^", "", "Ч", 7, 2, "="},
        {"Key S", "S", "", "С", 7, 7, "S"},
        {"Key M", "M", "", "М", 7, 6, "M"},
        {"Key I", "I", "", "И", 7, 5, "I"},
        {"Key T", "T", "", "Т", 7, 4, "T"},
        {"Key X", "X", "", "Ь", 7, 3, "X"},
        {"Key B", "B", "", "Б", 3, 1, "B"},
        {"Key @", "@", "", "Ю", 3, 2, "`"},
        {"Key ,", ",", "<", "", 3, 7, ","},
        {"Key /", "/", "?", "", 3, 6, "/"},
        {"Key _", "_", "", "", 3, 4, "PageUp"},
        {"Key Keyword", "ВР", "", "", 3, 3, "Left Alt, Right Alt", 1.0f, MatrixKey::kShift},
        gap(1.2f),
        {"Key Down", "↓", "", "", 11, 7, "Down"}},
       0.4f},
      {{{"Key Russian", "РУС", "", "", 6, 1, "PageDown", 1.0f, kModifier},
        gap(1.6f),
        {"Key Space", "", "", "", 3, 0, "Space", 8.0f, kPlain},
        gap(1.6f),
        {"Key Latin", "ЛАТ", "", "", 3, 5, "CapsLock", 1.0f, kModifier}},
       0.7f}};
  return kRows;
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller) : matrix_(controller, rows()) {}

std::uint8_t Keyboard::main_inputs(std::uint8_t driven) const {
  std::uint32_t down = 0;
  for (int line = 0; line < kMainLines; ++line) {
    if (((driven >> line) & 1) == 0) {
      down |= matrix_.line(static_cast<std::size_t>(line));
    }
  }
  return static_cast<std::uint8_t>(~down);
}

std::uint8_t Keyboard::function_inputs(std::uint8_t driven) const {
  std::uint32_t down = 0;
  for (int line = 0; line < kFunctionLines; ++line) {
    if (((driven >> line) & 1) == 0) {
      down |= matrix_.line(static_cast<std::size_t>(kMainLines + line));
    }
  }
  return static_cast<std::uint8_t>((~down >> kFunctionShift) & 0x0F);
}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(rows()); }

} // namespace vitrine::cores::lviv
