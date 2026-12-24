// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/z88/keyboard.h"

namespace vitrine::cores::z88 {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

// The rows as they are on the machine. ENTER is as tall as two of them. The diamond and square keys are shifts for
// commands and symbols; either can also be pressed and let go before the letter.
std::vector<MatrixRow> british_rows() {
  return {
      {{{"Key Esc", "ESC", "", "", 7, 5, "Escape", 1.0f, kModifier},
        {"Key 1", "1", "!", "", 5, 5, "1"},
        {"Key 2", "2", "@", "", 4, 5, "2"},
        {"Key 3", "3", "#", "", 3, 5, "3"},
        {"Key 4", "4", "$", "", 2, 5, "4"},
        {"Key 5", "5", "%", "", 1, 5, "5"},
        {"Key 6", "6", "^", "", 0, 5, "6"},
        {"Key 7", "7", "&", "", 0, 1, "7"},
        {"Key 8", "8", "*", "", 0, 0, "8"},
        {"Key 9", "9", "(", "", 3, 0, "9"},
        {"Key 0", "0", ")", "", 5, 0, "0"},
        {"Key -", "-", "_", "", 3, 7, "-"},
        {"Key =", "=", "+", "", 2, 7, "="},
        {"Key Backslash", "\\", "|", "", 1, 7, "\\"},
        {"Key Del", "DEL", "", "", 0, 7, "Backspace, Delete", 1.0f, kModifier}}},
      {{{"Key Tab", "TAB", "", "", 6, 5, "Tab", 1.25f, kModifier},
        {"Key Q", "Q", "", "", 5, 4, "Q"},
        {"Key W", "W", "", "", 4, 4, "W"},
        {"Key E", "E", "", "", 3, 4, "E"},
        {"Key R", "R", "", "", 2, 4, "R"},
        {"Key T", "T", "", "", 1, 4, "T"},
        {"Key Y", "Y", "", "", 0, 4, "Y"},
        {"Key U", "U", "", "", 1, 1, "U"},
        {"Key I", "I", "", "", 1, 0, "I"},
        {"Key O", "O", "", "", 2, 0, "O"},
        {"Key P", "P", "", "", 4, 0, "P"},
        {"Key [", "[", "{", "", 5, 7, "["},
        {"Key ]", "]", "}", "", 4, 7, "]"},
        {"Key Enter", "ENTER", "", "", 0, 6, "Return", 1.5f, kModifier}}},
      {{{"Key Diamond", "◇", "", "", 6, 4, "Left Ctrl, Right Ctrl", 1.5f, kShift},
        {"Key A", "A", "", "", 5, 3, "A"},
        {"Key S", "S", "", "", 4, 3, "S"},
        {"Key D", "D", "", "", 3, 3, "D"},
        {"Key F", "F", "", "", 2, 3, "F"},
        {"Key G", "G", "", "", 1, 3, "G"},
        {"Key H", "H", "", "", 0, 3, "H"},
        {"Key J", "J", "", "", 2, 1, "J"},
        {"Key K", "K", "", "", 3, 1, "K"},
        {"Key L", "L", "", "", 5, 1, "L"},
        {"Key ;", ";", ":", "", 6, 1, ";"},
        {"Key '", "'", "\"", "", 6, 0, "'"},
        {"Key £", "£", "~", "", 7, 0, "`"}}},
      {{{"Key Left Shift", "SHIFT", "", "", 6, 6, "Left Shift", 1.85f, kShift},
        {"Key Z", "Z", "", "", 5, 2, "Z"},
        {"Key X", "X", "", "", 4, 2, "X"},
        {"Key C", "C", "", "", 3, 2, "C"},
        {"Key V", "V", "", "", 2, 2, "V"},
        {"Key B", "B", "", "", 1, 2, "B"},
        {"Key N", "N", "", "", 0, 2, "N"},
        {"Key M", "M", "", "", 4, 1, "M"},
        {"Key ,", ",", "<", "", 6, 2, ","},
        {"Key .", ".", ">", "", 7, 2, "."},
        {"Key /", "/", "?", "", 7, 1, "/"},
        {"Key Right Shift", "SHIFT", "", "", 7, 7, "Right Shift", 1.65f, kShift},
        {"Key Up", "↑", "", "", 1, 6, "Up", 1.0f, kModifier}}},
      {{{"Key Index", "INDEX", "", "", 7, 4, "Home", 1.0f, kModifier},
        {"Key Menu", "MENU", "", "", 6, 3, "Page Up", 1.0f, kModifier},
        {"Key Help", "HELP", "", "", 6, 7, "Page Down", 1.0f, kModifier},
        {"Key Square", "□", "", "", 7, 6, "Left Alt", 1.0f, kShift},
        {"Key Space", "", "", "", 5, 6, "Space", 7.0f},
        {"Key Caps Lock", "CAPS LOCK", "", "", 7, 3, "CapsLock", 1.0f, kModifier},
        {"Key Left", "←", "", "", 4, 6, "Left", 1.0f, kModifier},
        {"Key Right", "→", "", "", 3, 6, "Right", 1.0f, kModifier},
        {"Key Down", "↓", "", "", 2, 6, "Down", 1.0f, kModifier}}},
  };
}

std::vector<MatrixRow> rows(Country country) {
  auto table = british_rows();
  for (const Legend& legend : legends(country)) {
    for (MatrixRow& row : table) {
      for (MatrixKey& key : row.keys) {
        if (key.line == legend.line && key.bit == legend.bit) {
          key.label = legend.label;
          key.shifted = legend.shifted;
          key.third = legend.third;
        }
      }
    }
  }
  return table;
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, Country country) : keys_(controller, z88::rows(country)) {}

std::uint8_t Keyboard::columns(std::uint8_t rows) const {
  std::uint32_t down = 0;
  for (std::size_t row = 0; row < kRows; ++row) {
    if (((rows >> row) & 1) == 0) {
      down |= keys_.line(row);
    }
  }
  return static_cast<std::uint8_t>(~down);
}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(british_rows()); }

} // namespace vitrine::cores::z88
