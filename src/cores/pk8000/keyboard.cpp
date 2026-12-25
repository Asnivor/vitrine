// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The contacts are documented by MAME's PK8000 driver (src/mame/ussr/pk8000.cpp, BSD-3-Clause, Miodrag Milanovic); what
// they give comes from the ROM's table at &27D6, and the rows and legends from photographs of a Vesta and a Hobby.

#include "cores/pk8000/keyboard.h"

#include <cstddef>

namespace vitrine::cores::pk8000 {
namespace {

constexpr int kLines = 10;

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;

MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

// The keys of the top row give their signs, and with Shift the digits.
const std::vector<MatrixRow>& rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key F1", "F1", "F6", "", 6, 5, "Right Alt+F1", 1.3f, kModifier},
        {"Key F2", "F2", "F7", "", 6, 6, "Right Alt+F2", 1.3f, kModifier},
        {"Key F3", "F3", "F8", "", 6, 7, "Right Alt+F3", 1.3f, kModifier},
        {"Key F4", "F4", "F9", "", 7, 0, "Right Alt+F4", 1.3f, kModifier},
        {"Key F5", "F5", "F10", "", 7, 1, "Right Alt+F5", 1.3f, kModifier},
        gap(5.5f),
        {"Key Stop", "СТОП", "", "", 7, 4, "PageUp", 1.4f, kAccent},
        gap(0.9f),
        {"Key Delete", "ИЗ", "", "", 8, 3, "Delete", 1.0f, kModifier},
        {"Key Insert", "ВЗ", "", "", 8, 2, "Insert", 1.0f, kModifier},
        {"Key Clear", "СТРН", "", "", 8, 1, "Home", 1.0f, kModifier}},
       0.0f},
      {{{"Key Esc", "ПРФ", "", "", 7, 2, "`", 0.9f, kModifier},
        {"Key ;", ";", "+", "", 1, 6, ";"},
        {"Key 1", "!", "1", "", 0, 1, "1"},
        {"Key 2", "\"", "2", "", 0, 2, "2"},
        {"Key 3", "#", "3", "", 0, 3, "3"},
        {"Key 4", "¤", "4", "", 0, 4, "4"},
        {"Key 5", "%", "5", "", 0, 5, "5"},
        {"Key 6", "&", "6", "", 0, 6, "6"},
        {"Key 7", "'", "7", "", 0, 7, "7"},
        {"Key 8", "(", "8", "", 1, 0, "8"},
        {"Key 9", ")", "9", "", 1, 1, "9"},
        {"Key 0", "", "0", "", 0, 0, "0"},
        {"Key -", "-", "=", "", 1, 3, "-"},
        {"Key _", "Ъ", "_", "", 2, 4, "="},
        {"Key Backspace", "⇦", "", "", 7, 5, "Backspace", 0.9f, kModifier},
        gap(0.5f),
        {"Key Pad 7", "7", "↖", "", 9, 0, "Keypad 7", 1.0f, kPlain},
        {"Key Up", "▲", "8", "", 8, 5, "Up, Keypad 8", 1.0f, kPlain},
        {"Key Pad 9", "9", "↘", "", 9, 1, "Keypad 9", 1.0f, kPlain}},
       0.0f},
      {{{"Key Tab", "ТАБ", "", "", 7, 3, "Tab", 1.25f, kModifier},
        {"Key J", "J", "", "Й", 3, 7, "J"},
        {"Key C", "C", "", "Ц", 3, 0, "C"},
        {"Key U", "U", "", "У", 5, 2, "U"},
        {"Key K", "K", "", "К", 4, 0, "K"},
        {"Key E", "E", "", "Е", 3, 2, "E"},
        {"Key N", "N", "", "Н", 4, 3, "N"},
        {"Key G", "G", "", "Г", 3, 4, "G"},
        {"Key [", "[", "", "Ш", 2, 0, "["},
        {"Key ]", "]", "", "Щ", 2, 2, "]"},
        {"Key Z", "Z", "", "З", 5, 7, "Z"},
        {"Key H", "H", "", "Х", 3, 5, "H"},
        {"Key :", ":", "*", "", 1, 5, "'"},
        {"Key Enter", "↵", "", "", 7, 7, "Return, Keypad Enter", 1.55f, kModifier},
        gap(0.5f),
        {"Key Left", "◀", "4", "", 8, 4, "Left, Keypad 4", 1.0f, kPlain},
        {"Key Pad 5", "5", "", "", 9, 2, "Keypad 5", 1.0f, kPlain},
        {"Key Right", "▶", "6", "", 8, 7, "Right, Keypad 6", 1.0f, kPlain}},
       0.0f},
      {{{"Key Ctrl", "УПР", "", "", 6, 1, "Left Ctrl", 1.6f, MatrixKey::kShift},
        {"Key F", "F", "", "Ф", 3, 3, "F"},
        {"Key Y", "Y", "", "Ы", 5, 6, "Y"},
        {"Key W", "W", "", "В", 5, 4, "W"},
        {"Key A", "A", "", "А", 2, 6, "A"},
        {"Key P", "P", "", "П", 4, 5, "P"},
        {"Key R", "R", "", "Р", 4, 7, "R"},
        {"Key O", "O", "", "О", 4, 4, "O"},
        {"Key L", "L", "", "Л", 4, 1, "L"},
        {"Key D", "D", "", "Д", 3, 1, "D"},
        {"Key V", "V", "", "Ж", 5, 3, "V"},
        {"Key \\", "\\", "", "Э", 2, 1, "\\"},
        {"Key .", ".", ">", "", 1, 4, "."},
        gap(1.7f),
        {"Key Pad 1", "1", "⇦", "", 9, 3, "Keypad 1", 1.0f, kPlain},
        {"Key Down", "▼", "2", "", 8, 6, "Down, Keypad 2", 1.0f, kPlain},
        {"Key Pad 3", "3", "⇨", "", 9, 4, "Keypad 3", 1.0f, kPlain}},
       0.0f},
      {{{"Key Shift", "РГ ↕", "", "", 6, 0, "Left Shift, Right Shift", 2.1f, MatrixKey::kShift},
        {"Key Q", "Q", "", "Я", 4, 6, "Q"},
        {"Key ^", "^", "", "Ч", 2, 3, "End"},
        {"Key S", "S", "", "С", 5, 0, "S"},
        {"Key M", "M", "", "М", 4, 2, "M"},
        {"Key I", "I", "", "И", 3, 6, "I"},
        {"Key T", "T", "", "Т", 5, 1, "T"},
        {"Key X", "X", "", "Ь", 5, 5, "X"},
        {"Key B", "B", "", "Б", 2, 7, "B"},
        {"Key @", "@", "", "Ю", 2, 5, "Scroll Lock"},
        {"Key ,", ",", "<", "", 1, 2, ","},
        {"Key /", "?", "/", "", 1, 7, "/"},
        {"Key Shift", "РГ ↕", "", "", 6, 0, "", 1.7f, MatrixKey::kShift},
        gap(0.5f),
        {"Key Pad 0", "0", "↤", "", 9, 6, "Keypad 0", 1.5f, kPlain},
        {"Key Pad .", ".", "↦", "", 9, 5, "Keypad .", 1.5f, kPlain}},
       0.0f},
      {{{"Key Lock", "○", "", "", 6, 4, "CapsLock", 1.25f, kModifier},
        {"Key Alf", "АЛФ", "", "", 6, 3, "Left Alt", 0.9f, MatrixKey::kShift},
        {"Key Space", "", "", "", 8, 0, "Space", 7.6f, kPlain},
        {"Key Graf", "ГРФ", "", "", 6, 2, "Right Ctrl", 0.9f, MatrixKey::kShift},
        {"Key Select", "СЕЛ", "", "", 7, 6, "PageDown", 1.25f, kModifier}},
       1.0f}};
  return kRows;
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller) : matrix_(controller, rows()) {}

std::uint8_t Keyboard::line(int number) const {
  const std::uint32_t down = number < kLines ? matrix_.line(static_cast<std::size_t>(number)) : 0;
  return static_cast<std::uint8_t>(~down);
}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(rows()); }

} // namespace vitrine::cores::pk8000
