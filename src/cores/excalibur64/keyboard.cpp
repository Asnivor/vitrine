// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/ausnz/excali64.cpp (BSD-3-Clause, copyright-holder Robbbert)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.

// The matrix is MAME's, checked with the ROM; the rows are a photograph's of the machine. The four keys marked 1 to 4
// round the space bar are the function keys.

#include "cores/excalibur64/keyboard.h"

namespace vitrine::cores::excalibur64 {
namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

constexpr MatrixKey key(int line, int bit, const char* control, const char* label, const char* shifted,
                        const char* host, float width = 1.0f, std::uint8_t look = kPlain) {
  return {control, label, shifted, "", line, bit, host, width, look};
}

} // namespace

std::vector<MatrixRow> keyboard_rows() {
  return {
      {{key(4, 7, "Key Line Insert", "LINE INSERT", "", "Insert", 1.0f, kModifier),
        key(4, 4, "Key Line Delete", "LINE DELETE", "", "Delete", 1.0f, kModifier), key(4, 6, "Key 1", "1", "!", "1"),
        key(4, 1, "Key 2", "2", "@", "2"), key(4, 3, "Key 3", "3", "#", "3"), key(4, 0, "Key 4", "4", "$", "4"),
        key(4, 2, "Key 5", "5", "%", "5"), key(7, 5, "Key 6", "6", "^", "6"), key(7, 7, "Key 7", "7", "&", "7"),
        key(7, 4, "Key 8", "8", "*", "8"), key(7, 6, "Key 9", "9", "(", "9"), key(7, 1, "Key 0", "0", ")", "0"),
        key(7, 3, "Key -", "-", "_", "-"), key(7, 0, "Key =", "=", "+", "="),
        key(7, 2, "Key Backspace", "BACK SPACE", "", "Backspace, Left", 1.0f, kModifier)},
       0.2f},
      {{key(4, 5, "Key Esc", "ESC", "", "Tab", 1.0f, kModifier),
        key(0, 4, "Key Tab", "TAB", "", "Right Alt", 1.4f, kModifier), key(0, 7, "Key Q", "Q", "", "Q"),
        key(0, 1, "Key W", "W", "", "W"), key(0, 3, "Key E", "E", "", "E"), key(0, 0, "Key R", "R", "", "R"),
        key(5, 5, "Key T", "T", "", "T"), key(5, 7, "Key Y", "Y", "", "Y"), key(5, 4, "Key U", "U", "", "U"),
        key(5, 6, "Key I", "I", "", "I"), key(5, 1, "Key O", "O", "", "O"), key(5, 3, "Key P", "P", "", "P"),
        key(5, 0, "Key [", "[", "{", "["), key(5, 2, "Key ]", "]", "}", "]")},
       0.2f},
      {{key(1, 4, "Key Ctrl", "CTRL", "", "Left Ctrl, Right Ctrl", 1.2f, kShift),
        key(-1, 0, "Key Caps Lock", "CAP LOCK", "", "CapsLock", 1.6f, kModifier), key(0, 6, "Key A", "A", "", "A"),
        key(6, 5, "Key S", "S", "", "S"), key(6, 4, "Key D", "D", "", "D"), key(6, 0, "Key F", "F", "", "F"),
        key(3, 5, "Key G", "G", "", "G"), key(3, 7, "Key H", "H", "", "H"), key(3, 4, "Key J", "J", "", "J"),
        key(3, 6, "Key K", "K", "", "K"), key(3, 1, "Key L", "L", "", "L"), key(3, 3, "Key ;", ";", ":", ";"),
        key(3, 0, "Key '", "'", "\"", "'"), key(3, 2, "Key Return", "RETURN", "", "Return", 1.4f, kModifier)}},
      {{key(0, 2, "Key Shift", "SHIFT", "", "Left Shift, Right Shift", 2.0f, kShift), key(6, 6, "Key Z", "Z", "", "Z"),
        key(6, 1, "Key X", "X", "", "X"), key(6, 3, "Key C", "C", "", "C"), key(6, 2, "Key V", "V", "", "V"),
        key(2, 4, "Key B", "B", "", "B"), key(2, 6, "Key N", "N", "", "N"), key(2, 1, "Key M", "M", "", "M"),
        key(2, 3, "Key ,", ",", "<", ","), key(2, 0, "Key .", ".", ">", "."), key(2, 2, "Key /", "/", "?", "/"),
        key(0, 2, "Key Shift", "SHIFT", "", "Left Shift, Right Shift", 1.8f, kShift)},
       1.3f},
      {{key(1, 6, "Key F1", "1", "", "Keypad 1", 1.0f, kPlain), key(1, 1, "Key F2", "2", "", "Keypad 2", 1.0f, kPlain),
        key(1, 3, "Key Space", "", "", "Space", 9.0f, kPlain), key(1, 0, "Key F3", "3", "", "Keypad 3", 1.0f, kPlain),
        key(1, 2, "Key F4", "4", "", "Keypad 4", 1.0f, kPlain)},
       1.7f}};
}

} // namespace vitrine::cores::excalibur64
