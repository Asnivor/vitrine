// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/super80/keyboard.h"

#include <string>

namespace vitrine::cores::super80 {

namespace {

using emu::KeyboardRow;
using emu::KeyCap;
using emu::KeyLegend;
using Place = KeyLegend::Place;

KeyCap key(const char* control, const char* label, const char* alt = "", float width = 1.0f) {
  KeyCap k;
  k.control = control;
  k.label = label;
  k.alt = alt;
  k.width = width;
  return k;
}

KeyCap modifier(const char* control, const char* label, float width = 1.0f) {
  KeyCap k = key(control, label, "", width);
  k.modifier = true;
  return k;
}

KeyCap sticky(const char* control, const char* label, float width = 1.0f) {
  KeyCap k = modifier(control, label, width);
  k.sticky = true;
  return k;
}

KeyCap gap(float width) {
  KeyCap k;
  k.width = width;
  return k;
}

// A key with its shifted symbol printed above its character (as on the machine's keycaps).
KeyCap symbol(const char* control, const char* main, const char* shifted) {
  KeyCap k = key(control, main, shifted);
  k.legends = {{Place::Main, main}, {Place::Top, shifted}};
  return k;
}

constexpr MatrixKey kMatrixKeys[] = {
    // row 0 (KEY.0)
    {"Key At", "@", "`", 0, 0},
    {"Key H", "H", "", 0, 1},
    {"Key P", "P", "", 0, 2},
    {"Key X", "X", "", 0, 3},
    {"Key 1", "1", "!", 0, 4},
    {"Key 9", "9", ")", 0, 5},
    {"Key Space", "SPACE", "", 0, 6},
    {"Key REPT", "REPT", "", 0, 7},
    // row 1 (KEY.1)
    {"Key A", "A", "", 1, 0},
    {"Key I", "I", "", 1, 1},
    {"Key Q", "Q", "", 1, 2},
    {"Key Y", "Y", "", 1, 3},
    {"Key 2", "2", "\"", 1, 4},
    {"Key Colon", ":", "*", 1, 5},
    {"Key Backspace", "BACKSPACE", "", 1, 6},
    {"Key Shift", "SHIFT", "", 1, 7},
    // row 2 (KEY.2)
    {"Key B", "B", "", 2, 0},
    {"Key J", "J", "", 2, 1},
    {"Key R", "R", "", 2, 2},
    {"Key Z", "Z", "", 2, 3},
    {"Key 3", "3", "#", 2, 4},
    {"Key Semicolon", ";", "+", 2, 5},
    {"Key TAB", "TAB", "", 2, 6},
    {"Key Fire", "FIRE", "", 2, 7},
    // row 3 (KEY.3)
    {"Key C", "C", "", 3, 0},
    {"Key K", "K", "", 3, 1},
    {"Key S", "S", "", 3, 2},
    {"Key Left Bracket", "[", "{", 3, 3},
    {"Key 4", "4", "$", 3, 4},
    {"Key Comma", ",", "<", 3, 5},
    {"Key Line Feed", "LINE FEED", "", 3, 6},
    {"Key CTRL", "CTRL", "", 3, 7},
    // row 4 (KEY.4)
    {"Key D", "D", "", 4, 0},
    {"Key L", "L", "", 4, 1},
    {"Key T", "T", "", 4, 2},
    {"Key Backslash", "\\", "|", 4, 3},
    {"Key 5", "5", "%", 4, 4},
    {"Key BRK", "BRK", "", 4, 5},
    {"Key RETURN", "RETURN", "", 4, 6},
    {"Key Right", "\xE2\x86\x92", "", 4, 7},
    // row 5 (KEY.5)
    {"Key E", "E", "", 5, 0},
    {"Key M", "M", "", 5, 1},
    {"Key U", "U", "", 5, 2},
    {"Key Right Bracket", "]", "}", 5, 3},
    {"Key 6", "6", "&", 5, 4},
    {"Key Period", ".", ">", 5, 5},
    {"Key ESC", "ESC", "", 5, 6},
    {"Key Left", "\xE2\x86\x90", "", 5, 7},
    // row 6 (KEY.6)
    {"Key F", "F", "", 6, 0},
    {"Key N", "N", "", 6, 1},
    {"Key V", "V", "", 6, 2},
    {"Key Caret", "^", "~", 6, 3},
    {"Key 7", "7", "'", 6, 4},
    {"Key Slash", "/", "?", 6, 5},
    {"Key DEL", "DEL", "", 6, 6},
    {"Key Down", "\xE2\x86\x93", "", 6, 7},
    // row 7 (KEY.7)
    {"Key G", "G", "", 7, 0},
    {"Key O", "O", "", 7, 1},
    {"Key W", "W", "", 7, 2},
    {"Key Minus", "-", "=", 7, 3},
    {"Key 8", "8", "(", 7, 4},
    {"Key 0", "0", "", 7, 5},
    {"Key LOCK", "LOCK", "", 7, 6},
    {"Key Up", "\xE2\x86\x91", "", 7, 7},
};

} // namespace

std::span<const MatrixKey> matrix_keys() { return kMatrixKeys; }

std::vector<KeyboardRow> keyboard_rows() {
  // The Super-80's keyboard, in its printed rows: the control keys left and right, the shifted symbol above each
  // key, the wide SHIFT, RETURN and SPACE keys.
  std::vector<KeyboardRow> rows(5);
  rows[0].keys = {modifier("Key ESC", "ESC"), key("Key 1", "1", "!"),
                  key("Key 2", "2", "\""),    key("Key 3", "3", "#"),
                  key("Key 4", "4", "$"),     key("Key 5", "5", "%"),
                  key("Key 6", "6", "&"),     key("Key 7", "7", "'"),
                  key("Key 8", "8", "("),     key("Key 9", "9", ")"),
                  key("Key 0", "0"),          key("Key Minus", "-", "="),
                  key("Key Caret", "^", "~"), modifier("Key Backspace", "BKSP", 1.5f)};
  for (auto& k : rows[0].keys) {
    if (k.control != "Key ESC" && k.control != "Key Backspace") {
      k.legends = {{Place::Main, k.label}, {Place::Top, k.alt}};
    }
  }
  rows[1].keys = {modifier("Key TAB", "TAB", 1.5f),
                  key("Key Q", "Q"),
                  key("Key W", "W"),
                  key("Key E", "E"),
                  key("Key R", "R"),
                  key("Key T", "T"),
                  key("Key Y", "Y"),
                  key("Key U", "U"),
                  key("Key I", "I"),
                  key("Key O", "O"),
                  key("Key P", "P"),
                  symbol("Key Left Bracket", "[", "{"),
                  symbol("Key Right Bracket", "]", "}"),
                  modifier("Key Line Feed", "LINE FEED", 1.5f)};
  rows[2].keys = {sticky("Key CTRL", "CTRL", 1.5f),
                  key("Key A", "A"),
                  key("Key S", "S"),
                  key("Key D", "D"),
                  key("Key F", "F"),
                  key("Key G", "G"),
                  key("Key H", "H"),
                  key("Key J", "J"),
                  key("Key K", "K"),
                  key("Key L", "L"),
                  symbol("Key Semicolon", ";", "+"),
                  symbol("Key Colon", ":", "*"),
                  symbol("Key At", "@", "`"),
                  modifier("Key RETURN", "RETURN", 1.75f)};
  rows[3].keys = {sticky("Key Shift", "SHIFT", 2.25f),
                  key("Key Z", "Z"),
                  key("Key X", "X"),
                  key("Key C", "C"),
                  key("Key V", "V"),
                  key("Key B", "B"),
                  key("Key N", "N"),
                  key("Key M", "M"),
                  symbol("Key Comma", ",", "<"),
                  symbol("Key Period", ".", ">"),
                  symbol("Key Slash", "/", "?"),
                  symbol("Key Backslash", "\\", "|"),
                  sticky("Key Shift", "SHIFT", 1.75f)};
  rows[4].keys = {sticky("Key LOCK", "LOCK", 1.25f),
                  modifier("Key REPT", "REPT", 1.25f),
                  key("Key Space", "", "", 7.0f),
                  modifier("Key BRK", "BRK", 1.25f),
                  modifier("Key DEL", "DEL", 1.25f),
                  key("Key Fire", "FIRE", "", 1.25f),
                  gap(0.25f),
                  modifier("Key Left", "\xE2\x86\x90"),
                  modifier("Key Down", "\xE2\x86\x93"),
                  modifier("Key Up", "\xE2\x86\x91"),
                  modifier("Key Right", "\xE2\x86\x92")};
  return rows;
}

} // namespace vitrine::cores::super80
