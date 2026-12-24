// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The contacts are documented by the machine's schematic and by MAME's IQ 151 driver (src/mame/zpa/iq151.cpp,
// BSD-3-Clause, Sandro Ronco); the rows and legends are the machine's, from photographs.

#include "cores/iq151/keyboard.h"

namespace vitrine::cores::iq151 {
namespace {

constexpr int kLines = 8;
constexpr int kModifierLine = 8; // not a line of the matrix: port C

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;
constexpr auto kShift = MatrixKey::kShift;

MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

const std::vector<MatrixRow>& rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key Break", "BR", "", "", -1, 0, "PageDown", 1.0f, kModifier},
        {"Key F1", "F1", "", "", 4, 7, "Keypad 1", 1.0f, kAccent},
        {"Key F2", "F2", "", "", 5, 7, "Keypad 2", 1.0f, kAccent},
        {"Key F3", "F3", "", "", 7, 7, "Keypad 3", 1.0f, kAccent},
        {"Key F4", "F4", "", "", 6, 7, "Keypad 4", 1.0f, kAccent},
        {"Key F5", "F5", "", "", 6, 4, "Keypad 5", 1.0f, kAccent},
        gap(2.0f),
        {"Key Delete Line", "DL", "", "", 5, 5, "Keypad -", 1.0f, kAccent},
        {"Key Insert Line", "IL", "", "", 6, 5, "Keypad +", 1.0f, kAccent},
        {"Key Delete Character", "DC", "", "", 4, 5, "Delete", 1.0f, kAccent},
        {"Key Insert Character", "IC", "", "", 4, 6, "Insert", 1.0f, kAccent}},
       5.0f},
      {{{"Key 1", "1", "!", "", 0, 0, "1"},
        {"Key 2", "2", "\"", "", 0, 1, "2"},
        {"Key 3", "3", "#", "", 0, 2, "3"},
        {"Key 4", "4", "$", "", 0, 3, "4"},
        {"Key 5", "5", "%", "", 0, 4, "5"},
        {"Key 6", "6", "&", "", 0, 5, "6"},
        {"Key 7", "7", "'", "", 0, 6, "7"},
        {"Key 8", "8", "(", "", 0, 7, "8"},
        {"Key 9", "9", ")", "", 4, 0, "9"},
        {"Key 0", "0", "", "", 5, 0, "0"},
        {"Key -", "-", "=", "", 7, 0, "-"},
        {"Key ^", "^", "~", "", 6, 0, "="},
        {"Key \\", "\\", "|", "", 5, 4, "\\"}},
       1.0f},
      {{{"Key Function A", "FA", "", "", kModifierLine, 6, "Left Alt", 1.0f, kShift},
        {"Key Q", "Q", "", "", 1, 0, "Q"},
        {"Key W", "W", "", "", 1, 1, "W"},
        {"Key E", "E", "", "", 1, 2, "E"},
        {"Key R", "R", "", "", 1, 3, "R"},
        {"Key T", "T", "", "", 1, 4, "T"},
        {"Key Y", "Y", "", "", 1, 5, "Y"},
        {"Key U", "U", "", "", 1, 6, "U"},
        {"Key I", "I", "", "", 1, 7, "I"},
        {"Key O", "O", "", "", 4, 1, "O"},
        {"Key P", "P", "", "", 5, 1, "P"},
        {"Key @", "@", "`", "", 7, 1, "`"},
        {"Key [", "[", "{", "", 6, 1, "["},
        {"Key _", "_", "■", "", 7, 4, "PageUp"},
        gap(1.5f),
        {"Key Up", "↑", "", "", 7, 5, "Up"}},
       0.5f},
      {{{"Key Ctrl", "CTRL", "", "", kModifierLine, 5, "Left Ctrl, Right Ctrl", 1.0f, kShift},
        {"Key A", "A", "", "", 2, 0, "A"},
        {"Key S", "S", "", "", 2, 1, "S"},
        {"Key D", "D", "", "", 2, 2, "D"},
        {"Key F", "F", "", "", 2, 3, "F"},
        {"Key G", "G", "", "", 2, 4, "G"},
        {"Key H", "H", "", "", 2, 5, "H"},
        {"Key J", "J", "", "", 2, 6, "J"},
        {"Key K", "K", "", "", 2, 7, "K"},
        {"Key L", "L", "", "", 4, 2, "L"},
        {"Key ;", ";", "+", "", 5, 2, ";"},
        {"Key :", ":", "*", "", 7, 2, "'"},
        {"Key ]", "]", "}", "", 6, 2, "]"},
        {"Key Enter", "CR", "", "", 4, 4, "Return", 1.0f, kModifier},
        gap(0.25f),
        {"Key Left", "←", "", "", 5, 6, "Left, Backspace"},
        {"Key Home", "↖", "", "", 6, 6, "Home"},
        {"Key Right", "→", "", "", 7, 6, "Right"}},
       0.75f},
      {{{"Key Shift", "SH", "", "", kModifierLine, 4, "Left Shift, Right Shift", 1.0f, kShift},
        {"Key Z", "Z", "", "", 3, 0, "Z"},
        {"Key X", "X", "", "", 3, 1, "X"},
        {"Key C", "C", "", "", 3, 2, "C"},
        {"Key V", "V", "", "", 3, 3, "V"},
        {"Key B", "B", "", "", 3, 4, "B"},
        {"Key N", "N", "", "", 3, 5, "N"},
        {"Key M", "M", "", "", 3, 6, "M"},
        {"Key ,", ",", "<", "", 3, 7, ","},
        {"Key .", ".", ">", "", 4, 3, "."},
        {"Key /", "/", "?", "", 5, 3, "/"},
        {"Key Space", "SP", "", "", 7, 3, "Space", 1.0f, kPlain},
        {"Key Shift", "SH", "", "", kModifierLine, 4, "Left Shift, Right Shift", 1.0f, kShift},
        {"Key Function B", "FB", "", "", kModifierLine, 7, "Right Alt", 1.0f, kShift},
        gap(1.0f),
        {"Key Down", "↓", "", "", 6, 3, "Down"}},
       1.0f}};
  return kRows;
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller)
    : matrix_(controller, rows()), break_key_(matrix_.key_index("Key Break")) {}

std::uint8_t Keyboard::port_a(std::uint8_t port_b) const {
  std::uint32_t low = 0;
  for (int line = 0; line < kLines; ++line) {
    if (((port_b >> line) & 1) == 0) {
      low |= matrix_.line(static_cast<std::size_t>(line));
    }
  }
  return static_cast<std::uint8_t>(~low);
}

std::uint8_t Keyboard::port_b(std::uint8_t port_a) const {
  std::uint8_t value = 0xFF;
  for (int line = 0; line < kLines; ++line) {
    if ((matrix_.line(static_cast<std::size_t>(line)) & ~std::uint32_t{port_a} & 0xFF) != 0) {
      value = static_cast<std::uint8_t>(value & ~(1 << line));
    }
  }
  return value;
}

std::uint8_t Keyboard::modifiers() const {
  return static_cast<std::uint8_t>(~matrix_.line(static_cast<std::size_t>(kModifierLine)) & 0xF0);
}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(rows()); }

} // namespace vitrine::cores::iq151
