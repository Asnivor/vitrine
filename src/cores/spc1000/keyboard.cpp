// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The matrix is MAME's (src/mame/samsung/spc1000.cpp, BSD-3-Clause), checked against the ROM's scan. The blocks and
// rows are a photograph's; it is too small for the legends, so which dark key is CTRL, CAPS, GRAPH or HOME is a guess.

#include "cores/spc1000/keyboard.h"

namespace vitrine::cores::spc1000 {
namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kSticky = MatrixKey::kSticky;
constexpr auto kShift = MatrixKey::kShift;
constexpr auto kAccent = MatrixKey::kAccent;

MatrixKey key(int line, int bit, const char* control, const char* label, const char* shifted, const char* host,
              float width = 1.0f, std::uint8_t look = kPlain) {
  return {control, label, shifted, "", line, bit, host, width, look};
}
MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

} // namespace

std::vector<MatrixRow> keyboard_rows() {
  return {
      {{key(5, 1, "Key F1", "F1", "", "Keypad 1", 1.4f, kModifier),
        key(6, 1, "Key F2", "F2", "", "Keypad 2", 1.4f, kModifier),
        key(7, 1, "Key F3", "F3", "", "Keypad 3", 1.4f, kModifier),
        key(8, 1, "Key F4", "F4", "", "Keypad 4", 1.4f, kModifier),
        key(9, 1, "Key F5", "F5", "", "Keypad 5", 1.4f, kModifier), gap(1.5f),
        key(9, 0, "Key IPL", "IPL", "", "End", 1.0f, kAccent),
        key(0, 4, "Key Break", "BREAK", "", "Pause", 1.0f, kModifier),
        key(3, 2, "Key Esc", "ESC", "", "Left Alt", 1.0f, kModifier),
        key(1, 1, "Key Home", "HOME", "CLR", "Home", 1.0f, kModifier),
        key(3, 0, "Key Del", "DEL", "INS", "Backspace, Delete", 1.0f, kModifier)},
       0.75f},
      {{key(1, 7, "Key 1", "1", "!", "1"), key(2, 7, "Key 2", "2", "\"", "2"), key(3, 7, "Key 3", "3", "#", "3"),
        key(4, 7, "Key 4", "4", "$", "4"), key(5, 7, "Key 5", "5", "%", "5"), key(6, 7, "Key 6", "6", "&", "6"),
        key(7, 7, "Key 7", "7", "'", "7"), key(8, 7, "Key 8", "8", "(", "8"), key(9, 7, "Key 9", "9", ")", "9"),
        key(9, 3, "Key 0", "0", "", "0"), key(9, 2, "Key -", "-", "=", "-"), key(1, 0, "Key ^", "^", "~", "="),
        key(4, 3, "Key \\", "\\", "|", "\\"), gap(0.6f), key(7, 2, "Key Up", "↑", "", "Up", 1.0f, kModifier)},
       0.9f},
      {{key(0, 2, "Key Ctrl", "CTRL", "", "Left Ctrl, Right Ctrl", 1.4f, kShift), key(1, 6, "Key Q", "Q", "", "Q"),
        key(2, 6, "Key W", "W", "", "W"), key(3, 6, "Key E", "E", "", "E"), key(4, 6, "Key R", "R", "", "R"),
        key(5, 6, "Key T", "T", "", "T"), key(6, 6, "Key Y", "Y", "", "Y"), key(7, 6, "Key U", "U", "", "U"),
        key(8, 6, "Key I", "I", "", "I"), key(9, 6, "Key O", "O", "", "O"), key(7, 3, "Key P", "P", "", "P"),
        key(6, 2, "Key @", "@", "`", "`"), key(3, 3, "Key [", "[", "{", "["), gap(0.6f),
        key(5, 2, "Key Left", "←", "", "Left", 1.0f, kModifier),
        key(4, 2, "Key Right", "→", "", "Right", 1.0f, kModifier)}},
      {{key(2, 0, "Key Caps", "CAPS", "LOCK", "CapsLock", 1.6f, kModifier), key(1, 5, "Key A", "A", "", "A"),
        key(2, 5, "Key S", "S", "", "S"), key(3, 5, "Key D", "D", "", "D"), key(4, 5, "Key F", "F", "", "F"),
        key(5, 5, "Key G", "G", "", "G"), key(6, 5, "Key H", "H", "", "H"), key(7, 5, "Key J", "J", "", "J"),
        key(8, 5, "Key K", "K", "", "K"), key(9, 5, "Key L", "L", "", "L"), key(9, 4, "Key ;", ";", "+", ";"),
        key(8, 3, "Key :", ":", "*", "'"), key(2, 3, "Key ]", "]", "}", "]"), gap(0.9f),
        key(8, 2, "Key Down", "↓", "", "Down", 1.0f, kModifier)}},
      {{key(0, 1, "Key Shift", "SHIFT", "", "Left Shift, Right Shift", 2.1f, kShift), key(2, 2, "Key Z", "Z", "", "Z"),
        key(6, 3, "Key X", "X", "", "X"), key(1, 4, "Key C", "C", "", "C"), key(2, 4, "Key V", "V", "", "V"),
        key(3, 4, "Key B", "B", "", "B"), key(4, 4, "Key N", "N", "", "N"), key(5, 4, "Key M", "M", "", "M"),
        key(6, 4, "Key ,", ",", "<", ","), key(7, 4, "Key .", ".", ">", "."), key(8, 4, "Key /", "/", "?", "/"),
        key(1, 3, "Key Return", "RETURN", "", "Return", 1.0f), key(0, 1, "Key Shift", "SHIFT", "", "", 1.5f, kShift)}},
      {{key(0, 6, "Key Graph", "GRAPH", "", "Right Alt", 1.25f, kModifier | kSticky),
        key(1, 2, "Key Space", "", "", "Space", 8.0f)},
       1.75f}};
}

// The matrix is MAME's (src/mame/samsung/spc1500.cpp, BSD-3-Clause, Miso Kim), checked with BASIC. No free photograph
// was at hand: the rows are a typewriter's and where the dark keys lie is a guess.
std::vector<MatrixRow> spc1500_keyboard_rows() {
  return {
      {{key(5, 1, "Key F1", "F1", "", "Keypad 1", 1.6f, kModifier),
        key(6, 1, "Key F2", "F2", "", "Keypad 2", 1.6f, kModifier),
        key(7, 1, "Key F3", "F3", "", "Keypad 3", 1.6f, kModifier),
        key(8, 1, "Key F4", "F4", "", "Keypad 4", 1.6f, kModifier),
        key(9, 1, "Key F5", "F5", "", "Keypad 5", 1.6f, kModifier), gap(3.0f),
        key(0, 4, "Key Break", "BREAK", "", "Pause", 1.3f, kModifier),
        key(4, 3, "Key Home", "HOME", "CLR", "Home", 1.3f, kModifier),
        key(4, 0, "Key Delete", "DEL", "INS", "Delete", 1.3f, kModifier)}},
      {{key(3, 2, "Key Esc", "ESC", "", "Left Alt", 1.0f, kModifier), key(1, 7, "Key 1", "1", "!", "1"),
        key(2, 7, "Key 2", "2", "@", "2"), key(3, 7, "Key 3", "3", "#", "3"), key(4, 7, "Key 4", "4", "$", "4"),
        key(5, 7, "Key 5", "5", "%", "5"), key(6, 7, "Key 6", "6", "^", "6"), key(7, 7, "Key 7", "7", "&", "7"),
        key(8, 7, "Key 8", "8", "*", "8"), key(9, 7, "Key 9", "9", "(", "9"), key(9, 3, "Key 0", "0", ")", "0"),
        key(9, 2, "Key -", "-", "_", "-"), key(1, 0, "Key =", "=", "+", "="), key(3, 3, "Key `", "`", "~", "`"),
        key(3, 0, "Key Backspace", "BS", "", "Backspace", 1.0f, kModifier)}},
      {{key(4, 2, "Key Tab", "TAB", "", "Tab", 1.5f, kModifier), key(1, 6, "Key Q", "Q", "", "Q"),
        key(2, 6, "Key W", "W", "", "W"), key(3, 6, "Key E", "E", "", "E"), key(4, 6, "Key R", "R", "", "R"),
        key(5, 6, "Key T", "T", "", "T"), key(6, 6, "Key Y", "Y", "", "Y"), key(7, 6, "Key U", "U", "", "U"),
        key(8, 6, "Key I", "I", "", "I"), key(9, 6, "Key O", "O", "", "O"), key(7, 3, "Key P", "P", "", "P"),
        key(6, 2, "Key [", "[", "{", "["), key(2, 3, "Key ]", "]", "}", "]"),
        key(0, 5, "Key \\", "\\", "|", "\\", 1.5f)}},
      {{key(0, 2, "Key Ctrl", "CTRL", "", "Left Ctrl, Right Ctrl", 1.75f, kShift), key(1, 5, "Key A", "A", "", "A"),
        key(2, 5, "Key S", "S", "", "S"), key(3, 5, "Key D", "D", "", "D"), key(4, 5, "Key F", "F", "", "F"),
        key(5, 5, "Key G", "G", "", "G"), key(6, 5, "Key H", "H", "", "H"), key(7, 5, "Key J", "J", "", "J"),
        key(8, 5, "Key K", "K", "", "K"), key(9, 5, "Key L", "L", "", "L"), key(9, 4, "Key ;", ";", ":", ";"),
        key(8, 3, "Key '", "'", "\"", "'"), key(1, 3, "Key Return", "RETURN", "", "Return", 2.25f, kModifier)}},
      {{key(0, 1, "Key Shift", "SHIFT", "", "Left Shift, Right Shift", 2.25f, kShift), key(2, 2, "Key Z", "Z", "", "Z"),
        key(6, 3, "Key X", "X", "", "X"), key(1, 4, "Key C", "C", "", "C"), key(2, 4, "Key V", "V", "", "V"),
        key(3, 4, "Key B", "B", "", "B"), key(4, 4, "Key N", "N", "", "N"), key(5, 4, "Key M", "M", "", "M"),
        key(6, 4, "Key ,", ",", "<", ","), key(7, 4, "Key .", ".", ">", "."), key(8, 4, "Key /", "/", "?", "/"),
        key(0, 1, "Key Shift", "SHIFT", "", "", 1.75f, kShift), key(3, 1, "Key Up", "↑", "", "Up", 1.0f, kModifier)}},
      {{key(2, 0, "Key Caps", "CAPS", "LOCK", "CapsLock", 1.3f, kModifier),
        key(0, 6, "Key Graph", "GRAPH", "", "Right Alt", 1.3f, kModifier | kSticky),
        key(1, 2, "Key Space", "", "", "Space", 6.4f), key(9, 0, "Key Hangul", "한글", "", "End", 1.3f, kAccent),
        gap(1.7f), key(2, 1, "Key Left", "←", "", "Left", 1.0f, kModifier),
        key(4, 1, "Key Down", "↓", "", "Down", 1.0f, kModifier),
        key(1, 1, "Key Right", "→", "", "Right", 1.0f, kModifier)}}};
}

} // namespace vitrine::cores::spc1000
