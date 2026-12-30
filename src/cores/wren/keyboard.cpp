// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME src/mame/misc/wren.cpp, commit 774a180df2b6ef9c53e48337792256817c50f768 (BSD-3-Clause,
// copyright-holders: Nigel Barnes): the matrix.

// The matrix agrees with the tables in the ROM (&04A8 of wren.u105). No photograph showed every key's place, so the rows
// are the usual ones of the time.

#include "cores/wren/keyboard.h"

namespace vitrine::cores::wren {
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
      {{key(5, 3, "Key F1", "F1", "", "Left Alt+1", 1.5f, kModifier),
        key(7, 0, "Key F2", "F2", "", "Left Alt+2", 1.5f, kModifier),
        key(7, 7, "Key F3", "F3", "", "Left Alt+3", 1.5f, kModifier),
        key(5, 6, "Key F4", "F4", "", "Left Alt+4", 1.5f, kModifier),
        key(5, 7, "Key F5", "F5", "", "Left Alt+5", 1.5f, kModifier),
        key(2, 0, "Key Home", "HOME", "", "Home", 1.5f, kModifier),
        key(0, 6, "Key Left", "\u2190", "", "Left", 1.0f, kModifier),
        key(0, 5, "Key Right", "\u2192", "", "Right", 1.0f, kModifier),
        key(0, 3, "Key Up", "\u2191", "", "Up", 1.0f, kModifier),
        key(4, 4, "Key Down", "\u2193", "", "Down", 1.0f, kModifier)},
       1.0f},
      {{key(7, 1, "Key Esc", "ESC", "", "PageUp", 1.0f, kModifier), key(5, 2, "Key 1", "1", "!", "1"),
        key(5, 1, "Key 2", "2", "\"", "2"), key(5, 0, "Key 3", "3", "\u00a3", "3"), key(4, 3, "Key 4", "4", "$", "4"),
        key(4, 2, "Key 5", "5", "%", "5"), key(4, 1, "Key 6", "6", "&", "6"), key(4, 0, "Key 7", "7", "'", "7"),
        key(3, 3, "Key 8", "8", "(", "8"), key(3, 2, "Key 9", "9", ")", "9"), key(3, 1, "Key 0", "0", "_", "0"),
        key(3, 0, "Key -", "-", "=", "-"), key(0, 0, "Key @", "@", "^", "`"), key(2, 1, "Key \\", "\\", "|", "\\"),
        key(0, 4, "Key Del", "DEL", "", "Backspace, Delete", 1.4f, kModifier)}},
      {{key(4, 5, "Key Tab", "TAB", "", "Tab", 1.5f, kModifier), key(7, 2, "Key Q", "Q", "", "Q"),
        key(7, 3, "Key W", "W", "", "W"), key(6, 0, "Key E", "E", "", "E"), key(6, 1, "Key R", "R", "", "R"),
        key(6, 2, "Key T", "T", "", "T"), key(6, 3, "Key Y", "Y", "", "Y"), key(1, 0, "Key U", "U", "", "U"),
        key(1, 1, "Key I", "I", "", "I"), key(1, 2, "Key O", "O", "", "O"), key(1, 3, "Key P", "P", "", "P"),
        key(2, 3, "Key [", "[", "{", "["), key(2, 2, "Key ]", "]", "}", "]"),
        key(0, 7, "Key Return", "RETURN", "", "Return", 1.9f, kModifier)}},
      {{key(kControlLine, 0, "Key Ctrl", "CTRL", "", "Left Ctrl, Right Ctrl", 1.7f, kShift),
        key(7, 6, "Key A", "A", "", "A"), key(7, 5, "Key S", "S", "", "S"), key(7, 4, "Key D", "D", "", "D"),
        key(6, 7, "Key F", "F", "", "F"), key(6, 4, "Key G", "G", "", "G"), key(6, 5, "Key H", "H", "", "H"),
        key(6, 6, "Key J", "J", "", "J"), key(1, 7, "Key K", "K", "", "K"), key(1, 6, "Key L", "L", "", "L"),
        key(1, 5, "Key ;", ";", "+", ";"), key(1, 4, "Key :", ":", "*", "'"),
        key(0, 1, "Key *", "*", "", "Keypad *", 1.0f, kModifier), key(0, 2, "Key #", "#", "", "Keypad /", 1.0f, kModifier)}},
      {{key(4, 7, "Key Caps Lock", "CAPS LOCK", "", "CapsLock", 1.1f, kModifier),
        key(kShiftLine, 0, "Key Shift", "SHIFT", "", "Left Shift, Right Shift", 1.5f, kShift),
        key(5, 5, "Key Z", "Z", "", "Z"), key(5, 4, "Key X", "X", "", "X"), key(3, 4, "Key C", "C", "", "C"),
        key(3, 5, "Key V", "V", "", "V"), key(3, 6, "Key B", "B", "", "B"), key(3, 7, "Key N", "N", "", "N"),
        key(2, 4, "Key M", "M", "", "M"), key(2, 5, "Key ,", ",", "<", ","), key(2, 6, "Key .", ".", ">", "."),
        key(2, 7, "Key /", "/", "?", "/"),
        key(kShiftLine, 0, "Key Shift", "SHIFT", "", "Left Shift, Right Shift", 1.8f, kShift)}},
      {{key(4, 6, "Key Space", "", "", "Space", 8.0f, kPlain)}, 3.4f}};
}

} // namespace vitrine::cores::wren
