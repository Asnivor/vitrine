// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The contacts are documented by MAME's Vector-06C driver (src/mame/ussr/vector06.cpp, BSD-3-Clause, Miodrag
// Milanovic); the rows and legends are the machine's, from a photograph.

#include "cores/vector06/keyboard.h"

namespace vitrine::cores::vector06 {
namespace {

constexpr int kColumns = 8;
constexpr int kNoLine = -1;

constexpr auto kModifier = MatrixKey::kModifier;

MatrixKey gap(float width) { return {"", "", "", "", kNoLine, 0, "", width}; }

const std::vector<MatrixRow>& rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key ;", ";", "+", "", 3, 3, ";"},
        {"Key 1", "1", "!", "", 2, 1, "1"},
        {"Key 2", "2", "\"", "", 2, 2, "2"},
        {"Key 3", "3", "#", "", 2, 3, "3"},
        {"Key 4", "4", "¤", "", 2, 4, "4"},
        {"Key 5", "5", "%", "", 2, 5, "5"},
        {"Key 6", "6", "&", "", 2, 6, "6"},
        {"Key 7", "7", "'", "", 2, 7, "7"},
        {"Key 8", "8", "(", "", 3, 0, "8"},
        {"Key 9", "9", ")", "", 3, 1, "9"},
        {"Key 0", "0", "", "", 2, 0, "0"},
        {"Key -", "-", "=", "", 3, 5, "-"},
        {"Key /", "/", "?", "", 3, 7, "/"},
        gap(1.0f),
        {"Key Load", "ВВОД", "", "", kNoLine, 0, "Keypad 7"},
        {"Key Lock", "БЛК", "", "", kNoLine, 0, "Keypad 8", 1.0f, MatrixKey::kSticky},
        {"Key Reset", "СБР", "", "", kNoLine, 0, "Keypad 9"}},
       0.8f},
      {{{"Key J", "J", "", "Й", 5, 2, "J"},
        {"Key C", "C", "", "Ц", 4, 3, "C"},
        {"Key U", "U", "", "У", 6, 5, "U"},
        {"Key K", "K", "", "К", 5, 3, "K"},
        {"Key E", "E", "", "Е", 4, 5, "E"},
        {"Key N", "N", "", "Н", 5, 6, "N"},
        {"Key G", "G", "", "Г", 4, 7, "G"},
        {"Key [", "[", "", "Ш", 7, 3, "["},
        {"Key ]", "]", "", "Щ", 7, 5, "]"},
        {"Key Z", "Z", "", "З", 7, 2, "Z"},
        {"Key H", "H", "", "Х", 5, 0, "H"},
        {"Key :", ":", "*", "", 3, 2, "'"},
        gap(1.7f),
        {"Key F1", "F1", "", "", 1, 3, "Keypad 4"},
        {"Key F2", "F2", "", "", 1, 4, "Keypad 5"},
        {"Key F3", "F3", "", "", 1, 5, "Keypad 6"}},
       1.1f},
      {{{"Key Ctrl", "УС", "", "", kNoLine, 0, "Left Ctrl, Right Ctrl", 1.0f, MatrixKey::kSticky},
        {"Key F", "F", "", "Ф", 4, 6, "F"},
        {"Key Y", "Y", "", "Ы", 7, 1, "Y"},
        {"Key W", "W", "", "В", 6, 7, "W"},
        {"Key A", "A", "", "А", 4, 1, "A"},
        {"Key P", "P", "", "П", 6, 0, "P"},
        {"Key R", "R", "", "Р", 6, 2, "R"},
        {"Key O", "O", "", "О", 5, 7, "O"},
        {"Key L", "L", "", "Л", 5, 4, "L"},
        {"Key D", "D", "", "Д", 4, 4, "D"},
        {"Key V", "V", "", "Ж", 6, 6, "V"},
        {"Key \\", "\\", "", "Э", 7, 4, "\\"},
        {"Key .", ".", ">", "", 3, 6, "."},
        gap(1.4f),
        {"Key F4", "F4", "", "", 1, 6, "Keypad 1"},
        {"Key F5", "F5", "", "", 1, 7, "Keypad 2"},
        {"Key AP2", "АР2", "", "", 1, 2, "Keypad 3"}},
       0.4f},
      {{{"Key Shift", "СС", "", "", kNoLine, 0, "Left Shift, Right Shift", 1.4f, MatrixKey::kShift},
        {"Key Q", "Q", "", "Я", 6, 1, "Q"},
        {"Key ^", "^", "", "Ч", 7, 6, "`"},
        {"Key S", "S", "", "С", 6, 3, "S"},
        {"Key M", "M", "", "М", 5, 5, "M"},
        {"Key I", "I", "", "И", 5, 1, "I"},
        {"Key T", "T", "", "Т", 6, 4, "T"},
        {"Key X", "X", "", "Ь", 7, 0, "X"},
        {"Key B", "B", "", "Б", 4, 2, "B"},
        {"Key @", "@", "", "Ю", 4, 0, "="},
        {"Key ,", ",", "<", "", 3, 4, ","},
        {"Key Enter", "ВК", "", "", 0, 2, "Return, Keypad Enter", 1.4f, kModifier},
        gap(1.4f),
        {"Key Home", "↖", "", "", 1, 0, "Home"},
        {"Key Up", "↑", "", "", 0, 5, "Up"},
        {"Key Clear", "СТР", "", "", 1, 1, "Delete"}},
       0.2f},
      {{{"Key Rus/Lat", "РУС", "", "", kNoLine, 0, "CapsLock, Left Alt", 1.4f, kModifier},
        {"Key Tab", "ТАБ", "", "", 0, 0, "Tab", 1.4f, kModifier},
        {"Key Space", "", "", "", 7, 7, "Space", 7.2f, kModifier},
        {"Key Line Feed", "ПС", "", "", 0, 1, "End", 1.5f, kModifier},
        {"Key Backspace", "ЗБ", "_", "", 0, 3, "Backspace", 1.5f, kModifier},
        gap(1.4f),
        {"Key Left", "←", "", "", 0, 4, "Left"},
        {"Key Down", "↓", "", "", 0, 7, "Down"},
        {"Key Right", "→", "", "", 0, 6, "Right"}},
       0.0f},
  };
  return kRows;
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller)
    : matrix_(controller, rows()), shift_(matrix_.key_index("Key Shift")), control_(matrix_.key_index("Key Ctrl")),
      cyrillic_(matrix_.key_index("Key Rus/Lat")), load_(matrix_.key_index("Key Load")),
      lock_(matrix_.key_index("Key Lock")), reset_(matrix_.key_index("Key Reset")) {}

std::uint8_t Keyboard::inputs(std::uint8_t driven) const {
  std::uint32_t closed = 0;
  for (int column = 0; column < kColumns; ++column) {
    if (((driven >> column) & 1) == 0) {
      closed |= matrix_.line(static_cast<std::size_t>(column));
    }
  }
  return static_cast<std::uint8_t>(~closed & 0xFF);
}

std::uint8_t Keyboard::modifiers() const {
  const int down = (matrix_.pressed(shift_) ? 0x20 : 0) | (matrix_.pressed(control_) ? 0x40 : 0) |
                   (matrix_.pressed(cyrillic_) ? 0x80 : 0);
  return static_cast<std::uint8_t>(~down & 0xE0);
}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(rows()); }

} // namespace vitrine::cores::vector06
