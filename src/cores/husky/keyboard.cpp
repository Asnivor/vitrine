// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Nigel Barnes, Barry Rodewald
// Derived from: MAME @ db241df3f0 src/mame/husky/husky.cpp and hunter2.cpp (the matrices)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/husky/keyboard.h"

namespace vitrine::cores::husky {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;
constexpr auto kPower = static_cast<std::uint8_t>(MatrixKey::kModifier | MatrixKey::kAccent);

constexpr std::size_t kRows = 7;

// Bits 0 to 7 are port A's, 8 to 15 port B's.
std::vector<MatrixRow> first_rows() {
  return {
      {{{"Key 1", "1", "HELP", "", 3, 4, "1"},
        {"Key 2", "2", ",", "", 3, 5, "2"},
        {"Key 3", "3", "&", "", 3, 6, "3"},
        {"Key 4", "4", "@", "", 3, 7, "4"},
        {"Key 5", "5", "CTRL", "", 3, 8, "5"},
        {"Key 6", "6", ".", "", 3, 9, "6"},
        {"Key 7", "7", "+", "", 3, 10, "7"},
        {"Key 8", "8", "↓", "", 3, 11, "8"},
        {"Key 9", "9", "↑", "", 3, 12, "9"},
        {"Key 0", "0", "DEL", "", 3, 13, "0"}}},
      {{{"Key Q", "Q", "!", "", 0, 4, "Q"},
        {"Key W", "W", "\"", "", 0, 5, "W"},
        {"Key E", "E", ";", "", 0, 6, "E"},
        {"Key R", "R", "[", "", 0, 7, "R"},
        {"Key T", "T", "]", "", 0, 8, "T"},
        {"Key Y", "Y", "\\", "", 0, 9, "Y"},
        {"Key U", "U", "/", "", 0, 10, "U"},
        {"Key I", "I", "(", "", 0, 11, "I"},
        {"Key O", "O", ")", "", 0, 12, "O"},
        {"Key P", "P", "BRK", "", 0, 13, "P"}}},
      {{{"Key A", "A", "?", "", 1, 4, "A"},
        {"Key S", "S", ">", "", 1, 5, "S"},
        {"Key D", "D", ":", "", 1, 6, "D"},
        {"Key F", "F", "'", "", 1, 7, "F"},
        {"Key G", "G", "`", "", 1, 8, "G"},
        {"Key H", "H", "#", "", 1, 9, "H"},
        {"Key J", "J", "*", "", 1, 10, "J"},
        {"Key K", "K", "=", "", 1, 11, "K"},
        {"Key L", "L", "ESC", "", 1, 12, "L"},
        {"Key Power", "PWR", "", "", -1, 0, "End", 1.0f, kPower}}},
      {{{"Key Shift", "SHIFT", "", "", 2, 4, "Left Shift, Right Shift", 1.0f, kShift},
        {"Key Space", "SPACE", "", "", 2, 5, "Space"},
        {"Key Z", "Z", "<", "", 2, 6, "Z"},
        {"Key X", "X", "$", "", 2, 7, "X"},
        {"Key C", "C", "%", "", 2, 8, "C"},
        {"Key V", "V", "INS", "", 2, 9, "V"},
        {"Key B", "B", "-", "", 2, 10, "B"},
        {"Key N", "N", "←", "", 2, 11, "N"},
        {"Key M", "M", "→", "", 2, 12, "M"},
        {"Key Enter", "ENTER", "", "", 2, 13, "Return", 1.0f, kModifier}}},
  };
}

std::vector<MatrixRow> hunter_rows() {
  return {
      {{{"Key 1", "1", "!", "", 5, 1, "1"},
        {"Key 2", "2", "@", "", 5, 0, "2"},
        {"Key 3", "3", "#", "", 6, 1, "3"},
        {"Key 4", "4", "$", "", 6, 0, "4"},
        {"Key 5", "5", "%", "", 0, 1, "5"},
        {"Key 6", "6", "^", "", 0, 0, "6"},
        {"Key 7", "7", "&", "", 1, 1, "7"},
        {"Key 8", "8", "*", "", 1, 0, "8"},
        {"Key 9", "9", "(", "", 2, 1, "9"},
        {"Key 0", "0", ")", "", 2, 0, "0"},
        {"Key -", "-", "_", "", 4, 1, "-"},
        {"Key =", "=", "+", "", 4, 0, "="},
        {"Key Up", "↑", "", "", 3, 1, "Up", 1.0f, kModifier},
        {"Key Esc", "ESC", "BRK", "", 3, 0, "Escape", 1.0f, kModifier}}},
      {{{"Key Q", "Q", "", "", 5, 3, "Q"},
        {"Key W", "W", "", "", 5, 2, "W"},
        {"Key E", "E", "", "", 6, 3, "E"},
        {"Key R", "R", "", "", 6, 2, "R"},
        {"Key T", "T", "", "", 0, 3, "T"},
        {"Key Y", "Y", "", "", 0, 2, "Y"},
        {"Key U", "U", "", "", 1, 3, "U"},
        {"Key I", "I", "", "", 1, 2, "I"},
        {"Key O", "O", "", "", 2, 3, "O"},
        {"Key P", "P", "", "", 2, 2, "P"},
        {"Key [", "[", "]", "", 4, 3, "["},
        {"Key Left", "←", "", "", 4, 2, "Left", 1.0f, kModifier},
        {"Key Ins", "INS", "LBL", "", 3, 3, "Insert", 1.0f, kModifier},
        {"Key Right", "→", "", "", 3, 2, "Right", 1.0f, kModifier}}},
      {{{"Key Ctl", "CTL", "FN", "", 5, 5, "Left Ctrl, Right Ctrl", 1.0f, kModifier},
        {"Key A", "A", "", "", 5, 4, "A"},
        {"Key S", "S", "", "", 6, 5, "S"},
        {"Key D", "D", "", "", 6, 4, "D"},
        {"Key F", "F", "", "", 0, 5, "F"},
        {"Key G", "G", "", "", 0, 4, "G"},
        {"Key H", "H", "", "", 1, 5, "H"},
        {"Key J", "J", "", "", 1, 4, "J"},
        {"Key K", "K", "", "", 2, 5, "K"},
        {"Key L", "L", "", "", 2, 4, "L"},
        {"Key ;", ";", ":", "", 4, 5, ";"},
        {"Key '", "'", "\"", "", 4, 4, "'"},
        {"Key Down", "↓", "", "", 3, 5, "Down", 1.0f, kModifier},
        {"Key Enter", "ENTER", "", "", 3, 4, "Return", 1.0f, kModifier}}},
      {{{"Key Shift", "SHIFT", "", "", 5, 7, "Left Shift, Right Shift", 1.0f, kShift},
        {"Key Z", "Z", "", "", 5, 6, "Z"},
        {"Key X", "X", "", "", 6, 7, "X"},
        {"Key C", "C", "", "", 6, 6, "C"},
        {"Key V", "V", "", "", 0, 7, "V"},
        {"Key B", "B", "", "", 0, 6, "B"},
        {"Key N", "N", "", "", 1, 7, "N"},
        {"Key M", "M", "", "", 1, 6, "M"},
        {"Key Space", "SPACE", "", "", 2, 7, "Space"},
        {"Key ,", ",", "<", "", 2, 6, ","},
        {"Key .", ".", ">", "", 4, 7, "."},
        {"Key /", "/", "?", "", 4, 6, "/"},
        {"Key Tab", "TAB", "", "", 3, 7, "Tab", 1.0f, kModifier},
        {"Key Backspace", "BS", "", "", 3, 6, "Backspace", 1.0f, kModifier}}},
      {{{"Key Power", "PWR", "", "", -1, 0, "End", 1.0f, kPower}}, 13.0f},
  };
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, bool first_husky)
    : keys_(controller, first_husky ? first_rows() : hunter_rows()), power_(keys_.key_index("Key Power")) {}

std::uint32_t Keyboard::columns(std::uint8_t rows) const {
  std::uint32_t down = 0;
  for (std::size_t row = 0; row < kRows; ++row) {
    if (((rows >> row) & 1) == 0) {
      down |= keys_.line(row);
    }
  }
  return ~down;
}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(hunter_rows()); }

} // namespace vitrine::cores::husky
