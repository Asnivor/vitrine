// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Sandro Ronco
// Derived from: MAME @ db241df3f0 src/mame/psion/psion.cpp (the matrices)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/psion2/keyboard.h"

namespace vitrine::cores::psion2 {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;
constexpr auto kRed = static_cast<std::uint8_t>(MatrixKey::kModifier | MatrixKey::kAccent);

constexpr std::size_t kRows = 7;
constexpr std::uint8_t kColumns = 0x7C;

// The Organiser II's, as they are on the machine; the line is the counter's bit, and the contact port 5's.
std::vector<MatrixRow> second_rows() {
  return {
      {{{"Key On", "ON/CLEAR", "", "", -1, 0, "Escape, Home", 1.0f, kRed},
        {"Key Mode", "MODE", "", "", 0, 2, "Tab", 1.0f, kModifier},
        {"Key Up", "↑", "CAP", "", 0, 3, "Up", 1.0f, kModifier},
        {"Key Down", "↓", "NUM", "", 0, 4, "Down", 1.0f, kModifier},
        {"Key Left", "←", "", "", 0, 5, "Left", 1.0f, kModifier},
        {"Key Right", "→", "", "", 0, 6, "Right", 1.0f, kModifier}}},
      {{{"Key A", "A", "<", "", 1, 6, "A"},
        {"Key B", "B", ">", "", 2, 6, "B"},
        {"Key C", "C", "(", "", 3, 6, "C"},
        {"Key D", "D", ")", "", 6, 6, "D"},
        {"Key E", "E", "%", "", 4, 6, "E"},
        {"Key F", "F", "/", "", 5, 6, "F"}}},
      {{{"Key G", "G", "=", "", 1, 5, "G"},
        {"Key H", "H", "\"", "", 2, 5, "H"},
        {"Key I", "I", "7", "", 3, 5, "I"},
        {"Key J", "J", "8", "", 6, 5, "J"},
        {"Key K", "K", "9", "", 4, 5, "K"},
        {"Key L", "L", "*", "", 5, 5, "L"}}},
      {{{"Key M", "M", ",", "", 1, 4, "M"},
        {"Key N", "N", "$", "", 2, 4, "N"},
        {"Key O", "O", "4", "", 3, 4, "O"},
        {"Key P", "P", "5", "", 6, 4, "P"},
        {"Key Q", "Q", "6", "", 4, 4, "Q"},
        {"Key R", "R", "-", "", 5, 4, "R"}}},
      {{{"Key S", "S", ";", "", 1, 3, "S"},
        {"Key T", "T", ":", "", 2, 3, "T"},
        {"Key U", "U", "1", "", 3, 3, "U"},
        {"Key V", "V", "2", "", 6, 3, "V"},
        {"Key W", "W", "3", "", 4, 3, "W"},
        {"Key X", "X", "+", "", 5, 3, "X"}}},
      {{{"Key Shift", "SHIFT", "", "", 1, 2, "Left Shift, Right Shift", 1.0f, kShift},
        {"Key Del", "DEL", "", "", 2, 2, "Backspace, Delete", 1.0f, kModifier},
        {"Key Y", "Y", "0", "", 3, 2, "Y"},
        {"Key Z", "Z", ".", "", 6, 2, "Z"},
        {"Key Space", "SPACE", "", "", 4, 2, "Space", 1.0f, kModifier},
        {"Key Exe", "EXE", "", "", 5, 2, "Return", 1.0f, kModifier}}},
  };
}

// The Organiser I's, which are in the same places with other marks above them.
std::vector<MatrixRow> first_rows() {
  return {
      {{{"Key On", "ON/CLEAR", "", "", -1, 0, "Escape, Home", 1.0f, kRed},
        {"Key Mode", "MODE", "HOME", "", 0, 6, "Tab", 1.0f, kModifier},
        {"Key Up", "SAVE", "↑", "", 0, 5, "Up", 1.0f, kModifier},
        {"Key Down", "FIND", "↓", "", 0, 4, "Down", 1.0f, kModifier},
        {"Key Left", "«", "←", "", 0, 3, "Left", 1.0f, kModifier},
        {"Key Right", "»", "→", "", 0, 2, "Right", 1.0f, kModifier}}},
      {{{"Key A", "A", "<", "", 1, 2, "A"},
        {"Key B", "B", ">", "", 2, 2, "B"},
        {"Key C", "C", "7", "", 3, 2, "C"},
        {"Key D", "D", "8", "", 6, 2, "D"},
        {"Key E", "E", "9", "", 4, 2, "E"},
        {"Key F", "F", "/", "", 5, 2, "F"}}},
      {{{"Key G", "G", "=", "", 1, 3, "G"},
        {"Key H", "H", "\"", "", 2, 3, "H"},
        {"Key I", "I", "4", "", 3, 3, "I"},
        {"Key J", "J", "5", "", 6, 3, "J"},
        {"Key K", "K", "6", "", 4, 3, "K"},
        {"Key L", "L", "*", "", 5, 3, "L"}}},
      {{{"Key M", "M", "%", "", 1, 4, "M"},
        {"Key N", "N", "$", "", 2, 4, "N"},
        {"Key O", "O", "1", "", 3, 4, "O"},
        {"Key P", "P", "2", "", 6, 4, "P"},
        {"Key Q", "Q", "3", "", 4, 4, "Q"},
        {"Key R", "R", "-", "", 5, 4, "R"}}},
      {{{"Key S", "S", ",", "", 1, 5, "S"},
        {"Key T", "T", ":", "", 2, 5, "T"},
        {"Key U", "U", "0", "", 3, 5, "U"},
        {"Key V", "V", ".", "", 6, 5, "V"},
        {"Key W", "W", "EE", "", 4, 5, "W"},
        {"Key X", "X", "+", "", 5, 5, "X"}}},
      {{{"Key Shift", "SHIFT", "", "", 1, 6, "Left Shift, Right Shift", 1.0f, kShift},
        {"Key Y", "Y", "(", "", 2, 6, "Y"},
        {"Key Z", "Z", ")", "", 3, 6, "Z"},
        {"Key Del", "DELETE", "", "", 4, 6, "Backspace, Delete", 1.0f, kModifier},
        {"Key Space", "SPACE", "", "", 6, 6, "Space", 1.0f, kModifier},
        {"Key Exe", "EXECUTE", "", "", 5, 6, "Return", 1.0f, kModifier}}},
  };
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, bool first_organiser)
    : keys_(controller, first_organiser ? first_rows() : second_rows()), on_(keys_.key_index("Key On")) {}

std::uint8_t Keyboard::columns(std::uint8_t rows) const {
  std::uint32_t down = 0;
  for (std::size_t row = 0; row < kRows; ++row) {
    if (((rows >> row) & 1) == 0) {
      down |= keys_.line(row);
    }
  }
  return static_cast<std::uint8_t>(~down & kColumns);
}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(second_rows()); }

} // namespace vitrine::cores::psion2
