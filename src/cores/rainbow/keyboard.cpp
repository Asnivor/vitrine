// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/rainbow/keyboard.h"

#include <cstddef>

namespace vitrine::cores::rainbow {
namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;
constexpr auto kAccent = MatrixKey::kAccent;

constexpr int kCodesALine = 8;

MatrixKey key(int code, const char* control, const char* label, const char* shifted, const char* host,
              float width = 1.0f, std::uint8_t look = kPlain) {
  return {control, label, shifted, "", code / kCodesALine, code % kCodesALine, host, width, look};
}
MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

// F1 to F12 are the host's own keys, so the row of functions is on Alt with the number row. The names on it are those
// of the Rainbow's strip.
std::vector<MatrixRow> keyboard_rows() {
  return {
      {{key(0x56, "Key Hold Screen", "HOLD SCREEN", "", "Left Alt + 1", 1.0f, kAccent),
        key(0x57, "Key Print Screen", "PRINT SCREEN", "", "Left Alt + 2", 1.0f, kAccent),
        key(0x58, "Key Set-Up", "SET-UP", "", "Left Alt + 3", 1.0f, kAccent),
        key(0x59, "Key F4", "F4", "", "Left Alt + 4", 1.0f, kAccent),
        key(0x5A, "Key Break", "BREAK", "", "Left Alt + 5", 1.0f, kAccent),
        gap(0.5f),
        key(0x64, "Key Interrupt", "INTER RUPT", "", "Left Alt + 6", 1.0f, kAccent),
        key(0x65, "Key Resume", "RESUME", "", "Left Alt + 7", 1.0f, kAccent),
        key(0x66, "Key Cancel", "CANCEL", "", "Left Alt + 8", 1.0f, kAccent),
        key(0x67, "Key Main Screen", "MAIN SCREEN", "", "Left Alt + 9", 1.0f, kAccent),
        key(0x68, "Key Exit", "EXIT", "", "Left Alt + 0", 1.0f, kAccent),
        gap(0.5f),
        key(0x71, "Key Esc", "ESC", "", "Escape", 1.0f, kAccent),
        key(0x72, "Key Backspace", "BS", "", "Left Alt + -", 1.0f, kAccent),
        key(0x73, "Key Line Feed", "LF", "", "Left Alt + =", 1.0f, kAccent),
        key(0x74, "Key Additional Options", "ADDTNL OPTIONS", "", "Left Alt + Backspace", 1.0f, kAccent),
        gap(0.5f),
        key(0x7C, "Key Help", "HELP", "", "Right Alt + 1", 1.0f, kAccent),
        key(0x7D, "Key Do", "DO", "", "Right Alt + 2", 2.0f, kAccent),
        gap(0.5f),
        key(0x80, "Key F17", "F17", "", "Right Alt + 3", 1.0f, kAccent),
        key(0x81, "Key F18", "F18", "", "Right Alt + 4", 1.0f, kAccent),
        key(0x82, "Key F19", "F19", "", "Right Alt + 5", 1.0f, kAccent),
        key(0x83, "Key F20", "F20", "", "Right Alt + 6", 1.0f, kAccent)}},
      {{key(0xBF, "Key `", "`", "~", "`"),
        key(0xC0, "Key 1", "1", "!", "1"),
        key(0xC5, "Key 2", "2", "@", "2"),
        key(0xCB, "Key 3", "3", "#", "3"),
        key(0xD0, "Key 4", "4", "$", "4"),
        key(0xD6, "Key 5", "5", "%", "5"),
        key(0xDB, "Key 6", "6", "^", "6"),
        key(0xE0, "Key 7", "7", "&", "7"),
        key(0xE5, "Key 8", "8", "*", "8"),
        key(0xEA, "Key 9", "9", "(", "9"),
        key(0xEF, "Key 0", "0", ")", "0"),
        key(0xF9, "Key -", "-", "_", "-"),
        key(0xF5, "Key =", "=", "+", "="),
        key(0xBC, "Key Delete", "<X]", "", "Backspace", 1.75f, kModifier),
        gap(0.5f),
        key(0x8A, "Key Find", "FIND", "", "Home", 1.0f, kModifier),
        key(0x8B, "Key Insert Here", "INSERT HERE", "", "Insert", 1.0f, kModifier),
        key(0x8C, "Key Remove", "RE MOVE", "", "Delete", 1.0f, kModifier),
        gap(0.5f),
        key(0xA1, "Keypad PF1", "PF1", "", "Right Alt + 7", 1.0f, kAccent),
        key(0xA2, "Keypad PF2", "PF2", "", "Right Alt + 8", 1.0f, kAccent),
        key(0xA3, "Keypad PF3", "PF3", "", "Right Alt + 9", 1.0f, kAccent),
        key(0xA4, "Keypad PF4", "PF4", "", "Right Alt + 0", 1.0f, kAccent)}},
      {{key(0xBE, "Key Tab", "TAB", "", "Tab", 1.5f, kModifier),
        key(0xC1, "Key Q", "Q", "", "Q"),
        key(0xC6, "Key W", "W", "", "W"),
        key(0xCC, "Key E", "E", "", "E"),
        key(0xD1, "Key R", "R", "", "R"),
        key(0xD7, "Key T", "T", "", "T"),
        key(0xDC, "Key Y", "Y", "", "Y"),
        key(0xE1, "Key U", "U", "", "U"),
        key(0xE6, "Key I", "I", "", "I"),
        key(0xEB, "Key O", "O", "", "O"),
        key(0xF0, "Key P", "P", "", "P"),
        key(0xFA, "Key [", "[", "{", "["),
        key(0xF6, "Key ]", "]", "}", "]"),
        key(0xBD, "Key Return", "RETURN", "", "Return", 1.25f, kModifier),
        gap(0.5f),
        key(0x8D, "Key Select", "SELECT", "", "End", 1.0f, kModifier),
        key(0x8E, "Key Previous Screen", "PREV SCREEN", "", "PageUp", 1.0f, kModifier),
        key(0x8F, "Key Next Screen", "NEXT SCREEN", "", "PageDown", 1.0f, kModifier),
        gap(0.5f),
        key(0x9D, "Keypad 7", "7", "", "Keypad 7"),
        key(0x9E, "Keypad 8", "8", "", "Keypad 8"),
        key(0x9F, "Keypad 9", "9", "", "Keypad 9"),
        key(0xA0, "Keypad -", "-", "", "Keypad -", 1.0f, kModifier)}},
      {{key(0xAF, "Key Ctrl", "CTRL", "", "Left Ctrl, Right Ctrl", 1.0f, kShift),
        key(0xB0, "Key Lock", "LOCK", "", "CapsLock", 1.0f, kModifier),
        key(0xC2, "Key A", "A", "", "A"),
        key(0xC7, "Key S", "S", "", "S"),
        key(0xCD, "Key D", "D", "", "D"),
        key(0xD2, "Key F", "F", "", "F"),
        key(0xD8, "Key G", "G", "", "G"),
        key(0xDD, "Key H", "H", "", "H"),
        key(0xE2, "Key J", "J", "", "J"),
        key(0xE7, "Key K", "K", "", "K"),
        key(0xEC, "Key L", "L", "", "L"),
        key(0xF2, "Key ;", ";", ":", ";"),
        key(0xFB, "Key '", "'", "\"", "'"),
        key(0xF7, "Key \\", "\\", "|", "\\", 1.75f),
        gap(1.5f),
        key(0xAA, "Key Up", "↑", "", "Up", 1.0f, kModifier),
        gap(1.5f),
        key(0x99, "Keypad 4", "4", "", "Keypad 4"),
        key(0x9A, "Keypad 5", "5", "", "Keypad 5"),
        key(0x9B, "Keypad 6", "6", "", "Keypad 6"),
        key(0x9C, "Keypad ,", ",", "", "Keypad +", 1.0f, kModifier)}},
      {{key(0xAE, "Key Shift", "SHIFT", "", "Left Shift, Right Shift", 1.5f, kShift),
        key(0xC9, "Key <", "<", ">", "NonUSBackslash"),
        key(0xC3, "Key Z", "Z", "", "Z"),
        key(0xC8, "Key X", "X", "", "X"),
        key(0xCE, "Key C", "C", "", "C"),
        key(0xD3, "Key V", "V", "", "V"),
        key(0xD9, "Key B", "B", "", "B"),
        key(0xDE, "Key N", "N", "", "N"),
        key(0xE3, "Key M", "M", "", "M"),
        key(0xE8, "Key ,", ",", ",", ","),
        key(0xED, "Key .", ".", ".", "."),
        key(0xF3, "Key /", "/", "?", "/"),
        key(0xAE, "Key Shift", "SHIFT", "", "", 2.25f, kShift),
        gap(0.5f),
        key(0xA7, "Key Left", "←", "", "Left", 1.0f, kModifier),
        key(0xA9, "Key Down", "↓", "", "Down", 1.0f, kModifier),
        key(0xA8, "Key Right", "→", "", "Right", 1.0f, kModifier),
        gap(0.5f),
        key(0x96, "Keypad 1", "1", "", "Keypad 1"),
        key(0x97, "Keypad 2", "2", "", "Keypad 2"),
        key(0x98, "Keypad 3", "3", "", "Keypad 3"),
        key(0x95, "Keypad Enter", "ENTER", "", "Keypad Enter", 1.0f, kModifier)}},
      {{key(0xB1, "Key Compose", "COMPOSE CHARACTER", "", "Right Alt + `", 2.0f, kModifier),
        key(0xD4, "Key Space", "", "", "Space", 9.0f), gap(7.75f), key(0x92, "Keypad 0", "0", "", "Keypad 0", 2.0f),
        key(0x94, "Keypad .", ".", "", "Keypad .")},
       1.0f},
  };
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller) : matrix_(controller, keyboard_rows()) {}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(keyboard_rows()); }

void Keyboard::sample(const emu::InputFrame& input) {
  matrix_.sample(input);
  devices::Lk201::Keys down;
  for (std::size_t code = 0; code < down.size(); ++code) {
    down[code] = (matrix_.line(code / kCodesALine) >> (code % kCodesALine) & 1) != 0;
  }
  device_.set_keys(down);
}

} // namespace vitrine::cores::rainbow
