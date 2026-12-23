// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The contacts are documented by MAME's PK8020 driver (src/mame/ussr/pk8020.cpp, BSD-3-Clause, Miodrag Milanovic), the
// rows by the keyboard drawing of Sergey Erokhin's Korvet emulator (keyboard.txt, GPL-2.0-or-later).

#include "cores/korvet/keyboard.h"

#include <cstddef>

namespace vitrine::cores::korvet {
namespace {

constexpr int kLinesPerGroup = 8;
constexpr std::uint16_t kSecondGroup = 0x0100;

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kShift = MatrixKey::kShift;

MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

// The letters stand in the Russian typewriter's order (ЙЦУКЕН), each with the Latin letter it sounds like. The keypad
// moves the cursor.
const std::vector<MatrixRow>& rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key F1", "F1", "F6", "", 10, 0, "Keypad /", 1.5f, kModifier},
        {"Key F2", "F2", "F7", "", 10, 1, "Keypad *", 1.5f, kModifier},
        {"Key F3", "F3", "F8", "", 10, 2, "Keypad -", 1.5f, kModifier},
        {"Key F4", "F4", "F9", "", 10, 3, "Keypad Plus", 1.5f, kModifier},
        {"Key F5", "F5", "F10", "", 10, 4, "PageDown", 1.5f, kModifier},
        gap(5.5f),
        {"Key Stop", "СТОП", "", "", 6, 2, "PageUp", 2.0f, kAccent},
        gap(1.0f),
        {"Key Delete", "ИЗ", "", "", 6, 3, "Delete", 1.0f, kModifier},
        {"Key Insert", "ВЗ", "", "", 6, 4, "Insert", 1.0f, kModifier},
        {"Key Clear", "СТРН", "", "", 6, 1, "Home", 1.0f, kModifier}},
       0.0f},
      {{{"Key Esc", "ПРФ", "", "", 7, 3, "Escape", 1.0f, kModifier},
        {"Key ;", ";", "+", "", 5, 3, "`"},
        {"Key 1", "1", "!", "", 4, 1, "1"},
        {"Key 2", "2", "\"", "", 4, 2, "2"},
        {"Key 3", "3", "#", "", 4, 3, "3"},
        {"Key 4", "4", "¤", "", 4, 4, "4"},
        {"Key 5", "5", "%", "", 4, 5, "5"},
        {"Key 6", "6", "&", "", 4, 6, "6"},
        {"Key 7", "7", "'", "", 4, 7, "7"},
        {"Key 8", "8", "(", "", 5, 0, "8"},
        {"Key 9", "9", ")", "", 5, 1, "9"},
        {"Key 0", "0", "", "", 4, 0, "0"},
        {"Key -", "-", "=", "", 5, 5, "-"},
        {"Key _", "_", "", "Ъ", 3, 7, "="},
        {"Key Backspace", "ЗБ", "", "", 6, 5, "Backspace", 1.0f, kModifier},
        gap(0.5f),
        {"Key Pad 7", "7", "", "", 8, 7, "Keypad 7"},
        {"Key Pad 8", "8", "↑", "", 9, 0, "Up, Keypad 8"},
        {"Key Pad 9", "9", "", "", 9, 1, "Keypad 9"}},
       0.0f},
      {{{"Key Tab", "ТАБ", "", "", 6, 6, "Tab", 1.4f, kModifier},
        {"Key J", "J", "", "Й", 1, 2, "J"},
        {"Key C", "C", "", "Ц", 0, 3, "C"},
        {"Key U", "U", "", "У", 2, 5, "U"},
        {"Key K", "K", "", "К", 1, 3, "K"},
        {"Key E", "E", "", "Е", 0, 5, "E"},
        {"Key N", "N", "", "Н", 1, 6, "N"},
        {"Key G", "G", "", "Г", 0, 7, "G"},
        {"Key [", "[", "", "Ш", 3, 3, "["},
        {"Key ]", "]", "", "Щ", 3, 5, "]"},
        {"Key Z", "Z", "", "З", 3, 2, "Z"},
        {"Key H", "H", "", "Х", 1, 0, "H"},
        {"Key :", ":", "*", "", 5, 2, ";"},
        {"Key Enter", "ВК", "", "", 6, 0, "Return, Keypad Enter", 1.6f, kModifier},
        gap(0.5f),
        {"Key Pad 4", "4", "←", "", 8, 4, "Left, Keypad 4"},
        {"Key Pad 5", "5", "", "", 8, 5, "Keypad 5"},
        {"Key Pad 6", "6", "→", "", 8, 6, "Right, Keypad 6"}},
       0.0f},
      {{{"Key Ctrl", "УПР", "", "", 7, 5, "Left Ctrl", 1.7f, kModifier | MatrixKey::kSticky},
        {"Key F", "F", "", "Ф", 0, 6, "F"},
        {"Key Y", "Y", "", "Ы", 3, 1, "Y"},
        {"Key W", "W", "", "В", 2, 7, "W"},
        {"Key A", "A", "", "А", 0, 1, "A"},
        {"Key P", "P", "", "П", 2, 0, "P"},
        {"Key R", "R", "", "Р", 2, 2, "R"},
        {"Key O", "O", "", "О", 1, 7, "O"},
        {"Key L", "L", "", "Л", 1, 4, "L"},
        {"Key D", "D", "", "Д", 0, 4, "D"},
        {"Key V", "V", "", "Ж", 2, 6, "V"},
        {"Key \\", "\\", "", "Э", 3, 4, "\\"},
        {"Key .", ".", ">", "", 5, 6, "."},
        gap(1.8f),
        {"Key Pad 1", "1", "", "", 8, 1, "Keypad 1"},
        {"Key Pad 2", "2", "↓", "", 8, 2, "Down, Keypad 2"},
        {"Key Pad 3", "3", "", "", 8, 3, "Keypad 3"}},
       0.0f},
      {{{"Key Left Shift", "РГ", "", "", 7, 0, "Left Shift", 2.0f, kShift},
        {"Key Q", "Q", "", "Я", 2, 1, "Q"},
        {"Key ^", "^", "", "Ч", 3, 6, "End"},
        {"Key S", "S", "", "С", 2, 3, "S"},
        {"Key M", "M", "", "М", 1, 5, "M"},
        {"Key I", "I", "", "И", 1, 1, "I"},
        {"Key T", "T", "", "Т", 2, 4, "T"},
        {"Key X", "X", "", "Ь", 3, 0, "X"},
        {"Key B", "B", "", "Б", 0, 2, "B"},
        {"Key @", "@", "", "Ю", 0, 0, "'"},
        {"Key ,", ",", "<", "", 5, 4, ","},
        {"Key /", "/", "?", "", 5, 7, "/"},
        {"Key Right Shift", "РГ", "", "", 7, 7, "Right Shift", 2.0f, kShift},
        gap(0.5f),
        {"Key Pad 0", "0", "", "", 8, 0, "Keypad 0", 1.5f},
        {"Key Pad .", ".", "", "", 9, 6, "Keypad .", 1.5f}},
       0.0f},
      {{{"Key Caps", "ФИКС", "", "", 7, 6, "CapsLock", 1.2f, kModifier},
        {"Key Alf", "АЛФ", "", "", 7, 1, "Left Alt", 1.2f, kModifier},
        {"Key Space", "", "", "", 6, 7, "Space", 7.0f},
        {"Key Graph", "ГРФ", "", "", 7, 2, "Right Alt", 1.2f, kModifier},
        {"Key Select", "СЕЛ", "", "", 7, 4, "Right Ctrl", 1.2f, kModifier}},
       2.0f}};
  return kRows;
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller) : matrix_(controller, rows()) {}

std::uint8_t Keyboard::read(std::uint16_t address) const {
  const int first = (address & kSecondGroup) != 0 ? kLinesPerGroup : 0;
  std::uint32_t down = 0;
  for (int line = 0; line < kLinesPerGroup; ++line) {
    if (((address >> line) & 1) != 0) {
      down |= matrix_.line(static_cast<std::size_t>(first + line));
    }
  }
  return static_cast<std::uint8_t>(down);
}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(rows()); }

} // namespace vitrine::cores::korvet
