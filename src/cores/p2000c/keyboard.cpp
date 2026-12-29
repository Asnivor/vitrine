// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The places are from the drawing of the keyboard's board in the System Reference and Service Manual, but for the key C
// of the figures: the drawing gives it the place of another key, and the terminal's ROM has it on X4 Y0.

#include "cores/p2000c/keyboard.h"

#include <cstdint>

namespace vitrine::cores::p2000c {
namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

constexpr MatrixKey key(int line, int column, const char* control, const char* label, const char* shifted,
                        const char* host, float width = 1.0f, std::uint8_t look = kPlain) {
  return {control, label, shifted, "", line, column, host, width, look};
}
constexpr MatrixKey gap() { return {.width = 0.4f}; }

} // namespace

std::vector<MatrixRow> keyboard_rows() {
  return {
      {{key(0, 9, "Key Esc", "ESC", "", "PageUp", 1.0f, kModifier),
        key(0, 0, "Key 1", "1", "!", "1"),
        key(0, 1, "Key 2", "2", "\"", "2"),
        key(0, 8, "Key 3", "3", "#", "3"),
        key(0, 7, "Key 4", "4", "$", "4"),
        key(0, 6, "Key 5", "5", "%", "5"),
        key(0, 5, "Key 6", "6", "&", "6"),
        key(0, 4, "Key 7", "7", "'", "7"),
        key(0, 3, "Key 8", "8", "(", "8"),
        key(9, 2, "Key 9", "9", ")", "9"),
        key(7, 2, "Key 0", "0", "=", "0"),
        key(8, 2, "Key -", "-", "_", "-"),
        key(8, 3, "Key ^", "^", "~", "="),
        key(8, 4, "Key Backspace", "⌫", "", "Backspace", 1.5f, kModifier),
        gap(),
        key(8, 5, "Key Insert", "INSERT", "", "Insert", 1.0f, kModifier),
        key(8, 6, "Key Search", "SEARCH", "", "Left Alt+S", 1.0f, kModifier),
        key(8, 7, "Key Delete", "DELETE", "", "Delete", 1.0f, kModifier),
        gap(),
        key(8, 8, "Key F1", "F1", "", "F1", 1.0f, kModifier),
        key(8, 1, "Key F2", "F2", "", "F2", 1.0f, kModifier),
        key(8, 0, "Key Print", "PRINT", "", "Left Alt+P", 1.0f, kModifier),
        key(4, 0, "Key Pad C", "C", "", "Keypad /", 1.0f, kModifier)}},
      {{key(1, 9, "Key Tab", "TAB", "", "Tab", 1.5f, kModifier),
        key(1, 0, "Key Q", "Q", "", "Q"),
        key(1, 1, "Key W", "W", "", "W"),
        key(1, 8, "Key E", "E", "", "E"),
        key(1, 7, "Key R", "R", "", "R"),
        key(1, 6, "Key T", "T", "", "T"),
        key(1, 5, "Key Y", "Y", "", "Y"),
        key(1, 4, "Key U", "U", "", "U"),
        key(1, 3, "Key I", "I", "", "I"),
        key(1, 2, "Key O", "O", "", "O"),
        key(6, 2, "Key P", "P", "", "P"),
        key(7, 3, "Key @", "@", "`", "'"),
        key(6, 3, "Key [", "[", "{", "["),
        key(5, 3, "Key Return", "", "", "Return", 1.0f, kModifier),
        gap(),
        key(7, 4, "Key Start/Stop", "START STOP", "", "PageDown", 1.0f, kModifier),
        key(7, 5, "Key Up", "↑", "", "Up", 1.0f, kModifier),
        key(7, 6, "Key Break", "BREAK", "", "End", 1.0f, kModifier),
        gap(),
        key(7, 7, "Key Pad 7", "7", "", "Keypad 7"),
        key(7, 8, "Key Pad 8", "8", "", "Keypad 8"),
        key(7, 1, "Key Pad 9", "9", "", "Keypad 9"),
        key(7, 0, "Key Pad .", ".", "", "Keypad .")}},
      {{key(13, 9, "Key Shift Lock", "LOCK", "", "CapsLock", 1.7f, kModifier),
        key(2, 9, "Key A", "A", "", "A"),
        key(2, 0, "Key S", "S", "", "S"),
        key(2, 1, "Key D", "D", "", "D"),
        key(2, 8, "Key F", "F", "", "F"),
        key(2, 7, "Key G", "G", "", "G"),
        key(2, 6, "Key H", "H", "", "H"),
        key(2, 5, "Key J", "J", "", "J"),
        key(2, 4, "Key K", "K", "", "K"),
        key(2, 3, "Key L", "L", "", "L"),
        key(2, 2, "Key ;", ";", "+", ";"),
        key(5, 2, "Key :", ":", "*", "`"),
        key(4, 3, "Key ]", "]", "}", "]"),
        key(5, 3, "Key Return", "RETURN", "", "Return", 0.8f, kModifier),
        gap(),
        key(6, 4, "Key Left", "←", "", "Left", 1.0f, kModifier),
        key(6, 5, "Key Home", "HOME", "", "Home", 1.0f, kModifier),
        key(6, 6, "Key Right", "→", "", "Right", 1.0f, kModifier),
        gap(),
        key(6, 7, "Key Pad 4", "4", "", "Keypad 4"),
        key(6, 8, "Key Pad 5", "5", "", "Keypad 5"),
        key(6, 1, "Key Pad 6", "6", "", "Keypad 6"),
        key(6, 0, "Key Pad -", "-", "", "Keypad -")}},
      {{key(11, 9, "Key Left Shift", "SHIFT", "", "Left Shift, Right Shift", 1.2f, kShift),
        key(3, 9, "Key \\", "\\", "|", "\\"),
        key(3, 0, "Key Z", "Z", "", "Z"),
        key(3, 1, "Key X", "X", "", "X"),
        key(3, 8, "Key C", "C", "", "C"),
        key(3, 7, "Key V", "V", "", "V"),
        key(3, 6, "Key B", "B", "", "B"),
        key(3, 5, "Key N", "N", "", "N"),
        key(3, 4, "Key M", "M", "", "M"),
        key(3, 3, "Key ,", ",", "<", ","),
        key(3, 2, "Key .", ".", ">", "."),
        key(4, 2, "Key /", "/", "?", "/"),
        key(11, 9, "Key Left Shift", "SHIFT", "", "Left Shift, Right Shift", 2.3f, kShift),
        gap(),
        key(5, 4, "Key Page Left", "PAGE ←", "", "Left Alt+Left", 1.0f, kModifier),
        key(5, 5, "Key Down", "↓", "", "Down", 1.0f, kModifier),
        key(5, 6, "Key Page Right", "PAGE →", "", "Left Alt+Right", 1.0f, kModifier),
        gap(),
        key(5, 7, "Key Pad 1", "1", "", "Keypad 1"),
        key(5, 8, "Key Pad 2", "2", "", "Keypad 2"),
        key(5, 1, "Key Pad 3", "3", "", "Keypad 3"),
        key(5, 0, "Key Pad +", "+", "", "Keypad +")}},
      {{{.width = 1.5f},
        key(10, 9, "Key Supershift", "⇑⇑", "", "Left Alt", 1.3f, kShift),
        key(12, 9, "Key Ctrl", "CTRL", "", "Left Ctrl, Right Ctrl", 1.0f, kShift),
        key(4, 9, "Key Space", "", "", "Space", 6.2f),
        key(12, 9, "Key Ctrl", "CTRL", "", "Left Ctrl, Right Ctrl", 1.0f, kShift),
        key(10, 9, "Key Supershift", "⇑⇑", "", "Left Alt", 1.3f, kShift),
        {.width = 2.6f},
        key(4, 4, "Key Attention", "!", "", "Left Alt+1", 1.0f, kModifier),
        key(4, 5, "Key Help", "?", "", "Left Alt+2", 1.0f, kModifier),
        key(4, 6, "Key Cancel", "CANCEL", "", "Left Alt+3", 1.0f, kModifier),
        gap(),
        key(4, 7, "Key Pad 0", "0", "", "Keypad 0"),
        key(4, 8, "Key Pad 00", "00", "", "Keypad *"),
        key(4, 1, "Key Pad 000", "000", "", "Keypad Enter")}},
  };
}

} // namespace vitrine::cores::p2000c
