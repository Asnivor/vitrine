// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The contacts are documented by MAME's UT-88 and Mikro-80 drivers (src/mame/ussr/ut88.cpp, mikro80.cpp, BSD-3-Clause,
// Miodrag Milanovic) and agree with the monitors' own tables. The rows and legends are those of the drawing published
// with the UT-88's display module, which shows no cursor keys; they are put at the right here.

#include "cores/ut88/keyboard.h"

#include <cstddef>

namespace vitrine::cores::ut88 {
namespace {

constexpr int kLines = 8;
constexpr std::size_t kShiftLine = 8; // the three keys on port C, kept as a ninth line
constexpr std::uint8_t kContacts = 0x7F;

constexpr auto kModifier = MatrixKey::kModifier;

MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

const std::vector<MatrixRow>& rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key ;", ";", "+", "", 1, 4, ";"},
        {"Key 1", "1", "!", "", 0, 1, "1"},
        {"Key 2", "2", "\"", "", 0, 2, "2"},
        {"Key 3", "3", "#", "", 0, 3, "3"},
        {"Key 4", "4", "¤", "", 0, 4, "4"},
        {"Key 5", "5", "%", "", 0, 5, "5"},
        {"Key 6", "6", "&", "", 0, 6, "6"},
        {"Key 7", "7", "'", "", 1, 0, "7"},
        {"Key 8", "8", "(", "", 1, 1, "8"},
        {"Key 9", "9", ")", "", 1, 2, "9"},
        {"Key 0", "0", "", "", 0, 0, "0"},
        {"Key -", "-", "=", "", 1, 6, "-"},
        {"Key Russian", "РУС", "", "", 8, 0, "Left Alt, Right Alt", 1.0f, MatrixKey::kShift},
        gap(0.9f),
        {"Key Clear", "СТР", "", "", 7, 5, "Delete", 1.0f, kModifier},
        {"Key Home", "↖", "", "", 7, 6, "Home", 1.0f, kModifier}},
       0.0f},
      {{{"Key J", "J", "", "Й", 3, 5, "J"},
        {"Key C", "C", "", "Ц", 2, 5, "C"},
        {"Key U", "U", "", "У", 5, 2, "U"},
        {"Key K", "K", "", "К", 3, 6, "K"},
        {"Key E", "E", "", "Е", 3, 0, "E"},
        {"Key N", "N", "", "Н", 4, 2, "N"},
        {"Key G", "G", "", "Г", 3, 2, "G"},
        {"Key [", "[", "", "Ш", 6, 1, "["},
        {"Key ]", "]", "", "Щ", 6, 3, "]"},
        {"Key Z", "Z", "", "З", 6, 0, "Z"},
        {"Key H", "H", "", "Х", 3, 3, "H"},
        {"Key :", ":", "*", "", 1, 3, "'"},
        {"Key Enter", "ВК", "", "", 7, 4, "Return", 1.0f, kModifier}},
       0.5f},
      {{{"Key Ctrl", "УС", "", "", 8, 1, "Left Ctrl, Right Ctrl", 1.0f, MatrixKey::kShift},
        {"Key F", "F", "", "Ф", 3, 1, "F"},
        {"Key Y", "Y", "", "Ы", 5, 6, "Y"},
        {"Key W", "W", "", "В", 5, 4, "W"},
        {"Key A", "A", "", "А", 2, 3, "A"},
        {"Key P", "P", "", "П", 4, 4, "P"},
        {"Key R", "R", "", "Р", 4, 6, "R"},
        {"Key O", "O", "", "О", 4, 3, "O"},
        {"Key L", "L", "", "Л", 4, 0, "L"},
        {"Key D", "D", "", "Д", 2, 6, "D"},
        {"Key V", "V", "", "Ж", 5, 3, "V"},
        {"Key \\", "\\", "", "Э", 6, 2, "\\"},
        {"Key .", ".", ">", "", 2, 0, "."},
        gap(1.4f),
        {"Key Up", "↑", "", "", 7, 2, "Up"}},
       0.25f},
      {{{"Key Shift", "СС", "", "", 8, 2, "Left Shift, Right Shift", 1.0f, MatrixKey::kShift},
        {"Key Q", "Q", "", "Я", 4, 5, "Q"},
        {"Key ^", "^", "", "Ч", 6, 4, "="},
        {"Key S", "S", "", "С", 5, 0, "S"},
        {"Key M", "M", "", "М", 4, 1, "M"},
        {"Key I", "I", "", "И", 3, 4, "I"},
        {"Key T", "T", "", "Т", 5, 1, "T"},
        {"Key X", "X", "", "Ь", 5, 5, "X"},
        {"Key B", "B", "", "Б", 2, 4, "B"},
        {"Key @", "@", "", "Ю", 2, 2, "`"},
        {"Key ,", ",", "<", "", 1, 5, ","},
        {"Key /", "/", "?", "", 2, 1, "/"},
        {"Key _", "_", "", "", 6, 5, "PageUp"},
        gap(0.4f),
        {"Key Left", "←", "", "", 7, 1, "Left"},
        {"Key Down", "↓", "", "", 7, 3, "Down"},
        {"Key Right", "→", "", "", 7, 0, "Right"}},
       0.5f},
      {{{"Key Space", "", "", "", 6, 6, "Space", 8.0f}}, 3.0f}};
  return kRows;
}

const std::vector<MatrixRow>& keypad_rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key C", "C", "", "", 1, 4, "C"},
        {"Key D", "D", "", "", 1, 5, "D"},
        {"Key E", "E", "", "", 1, 6, "E"},
        {"Key F", "F", "", "", 1, 7, "F"}}},
      {{{"Key 8", "8", "", "", 1, 0, "8, Keypad 8"},
        {"Key 9", "9", "", "", 1, 1, "9, Keypad 9"},
        {"Key A", "A", "", "", 1, 2, "A"},
        {"Key B", "B", "", "", 1, 3, "B"}}},
      {{{"Key 4", "4", "", "", 0, 4, "4, Keypad 4"},
        {"Key 5", "5", "", "", 0, 5, "5, Keypad 5"},
        {"Key 6", "6", "", "", 0, 6, "6, Keypad 6"},
        {"Key 7", "7", "", "", 0, 7, "7, Keypad 7"},
        gap(0.5f),
        {"Key Step Back", "ШН", "", "", 2, 0, "Backspace", 1.0f, kModifier}}},
      {{{"Key 0", "0", "", "", 0, 0, "0, Keypad 0"},
        {"Key 1", "1", "", "", 0, 1, "1, Keypad 1"},
        {"Key 2", "2", "", "", 0, 2, "2, Keypad 2"},
        {"Key 3", "3", "", "", 0, 3, "3, Keypad 3"},
        gap(0.5f)}}};
  return kRows;
}

} // namespace

// ---- Keyboard ----

Keyboard::Keyboard(emu::ControllerDefinition& controller) : matrix_(controller, rows()) {}

std::uint8_t Keyboard::inputs(std::uint8_t driven) const {
  std::uint32_t down = 0;
  for (int line = 0; line < kLines; ++line) {
    if (((driven >> line) & 1) == 0) {
      down |= matrix_.line(static_cast<std::size_t>(line));
    }
  }
  return static_cast<std::uint8_t>(~(down & kContacts));
}

std::uint8_t Keyboard::shifts() const { return static_cast<std::uint8_t>(~matrix_.line(kShiftLine)); }

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(rows()); }

// ---- HexKeypad ----

HexKeypad::HexKeypad(emu::ControllerDefinition& controller) : matrix_(controller, keypad_rows()) {}

std::uint8_t HexKeypad::code() const {
  constexpr std::uint8_t kZeroKey = 0x10;
  constexpr std::uint8_t kStepBackKey = 0x80;
  constexpr int kUpperDigits = 8;
  const std::uint32_t lower = matrix_.line(0);
  const std::uint32_t upper = matrix_.line(1);
  if ((lower & 1) != 0) {
    return kZeroKey;
  }
  if (matrix_.line(2) != 0) {
    return kStepBackKey;
  }
  for (int digit = 0; digit < kUpperDigits; ++digit) {
    if (((upper >> digit) & 1) != 0) {
      return static_cast<std::uint8_t>(kUpperDigits + digit);
    }
  }
  for (int digit = 1; digit < kUpperDigits; ++digit) {
    if (((lower >> digit) & 1) != 0) {
      return static_cast<std::uint8_t>(digit);
    }
  }
  return 0;
}

std::vector<emu::KeyboardRow> HexKeypad::layout() const {
  auto drawn = matrix_.layout();
  emu::KeyCap reset;
  reset.control = "Reset"; // the board's own button, which the monitor's commands end with
  reset.label = "УСТ";
  reset.accent = true;
  drawn.back().keys.push_back(std::move(reset));
  return drawn;
}

std::map<std::string, std::string> HexKeypad::bindings() { return MatrixKeyboard::bindings(keypad_rows()); }

} // namespace vitrine::cores::ut88
