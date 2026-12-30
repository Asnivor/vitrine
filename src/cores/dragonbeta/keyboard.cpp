// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) Nathan Woods (the matrix)
// Derived from: MAME @ db241df3f0 src/mame/trs/dgn_beta.cpp (BSD-3-Clause): which key is where in the matrix
// Modifications and the rest: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/dragonbeta/keyboard.h"

#include <array>
#include <string>
#include <utility>

namespace vitrine::cores::dragonbeta {

namespace {

constexpr std::array<Key, 70> kKeys = {{
    {"Key SHIFT", 0, 0},        {"Key ALT", 0, 1},       {"Key CLEAR", 0, 2},     {"Key 8", 0, 3},
    {"Key CTRL", 0, 4},         {"Key CAPS LOCK", 0, 5}, {"Key ESC", 0, 6},       {"Key B", 1, 0},
    {"Key J", 1, 1},            {"Key I", 1, 2},         {"Key 9", 1, 3},         {"Key U", 1, 4},
    {"Key H", 1, 5},            {"Key 7", 1, 6},         {"Key N", 2, 0},         {"Key K", 2, 1},
    {"Key O", 2, 2},            {"Key 0", 2, 3},         {"Key Y", 2, 4},         {"Key G", 2, 5},
    {"Key 6", 2, 6},            {"Key M", 3, 0},         {"Key L", 3, 1},         {"Key P", 3, 2},
    {"Key Minus", 3, 3},        {"Key T", 3, 4},         {"Key F", 3, 5},         {"Key 5", 3, 6},
    {"Key Comma", 4, 0},        {"Key SemiColon", 4, 1}, {"Key At", 4, 2},        {"Key Caret", 4, 3},
    {"Key V", 4, 4},            {"Key D", 4, 5},         {"Key 4", 4, 6},         {"Key Period", 5, 0},
    {"Key Colon", 5, 1},        {"Key Backslash", 5, 2}, {"Key Left Bracket", 5, 3}, {"Key R", 5, 4},
    {"Key S", 5, 5},            {"Key 3", 5, 6},         {"Key Slash", 6, 0},     {"Key ENTER", 6, 1},
    {"Key DELETE", 6, 2},       {"Key Right Bracket", 6, 3}, {"Key C", 6, 4},     {"Key X", 6, 5},
    {"Key SPACE", 6, 6},        {"Key Pad Asterisk", 7, 0}, {"Key Pad 7", 7, 1},  {"Key Pad 4", 7, 2},
    {"Key Pad 1", 7, 3},        {"Key E", 7, 4},         {"Key Z", 7, 5},         {"Key 2", 7, 6},
    {"Key Pad 0", 8, 0},        {"Key Pad 8", 8, 1},     {"Key Pad 5", 8, 2},     {"Key Pad 2", 8, 3},
    {"Key W", 8, 4},            {"Key A", 8, 5},         {"Key 1", 8, 6},         {"Key Pad Hash", 9, 0},
    {"Key Pad 9", 9, 1},        {"Key Pad 6", 9, 2},     {"Key Pad 3", 9, 3},     {"Key Q", 9, 4},
    {"Key TAB", 9, 5},          {"Key Pad Period", 9, 6},
}};

emu::KeyCap key(const char* control, std::string label, float width = 1.0f, std::string alt = {}) {
  emu::KeyCap cap;
  cap.control = control;
  cap.label = std::move(label);
  cap.alt = std::move(alt);
  cap.width = width;
  return cap;
}

emu::KeyCap modifier(const char* control, std::string label, float width) {
  auto cap = key(control, std::move(label), width);
  cap.sticky = true;
  cap.modifier = true;
  return cap;
}

emu::KeyCap dark(const char* control, std::string label, float width = 1.0f) {
  auto cap = key(control, std::move(label), width);
  cap.modifier = true;
  return cap;
}

// Between the typewriter's keys and the keypad.
emu::KeyCap gap(float width) { return key("", "", width); }

} // namespace

std::span<const Key> keys() { return kKeys; }

// No picture of the keyboard was to be had. The matrix says how it was laid out: its bits 0 to 3 are the four rows from
// the bottom up as the hands' right half and the keypad have them. The shifted characters are what OS-9 makes of them.
std::vector<emu::KeyboardRow> keyboard_rows() {
  std::vector<emu::KeyboardRow> rows;
  rows.push_back({{dark("Key ESC", "ESC"), key("Key 1", "1", 1, "!"), key("Key 2", "2", 1, "\""),
                   key("Key 3", "3", 1, "#"), key("Key 4", "4", 1, "$"), key("Key 5", "5", 1, "%"),
                   key("Key 6", "6", 1, "&"), key("Key 7", "7", 1, "'"), key("Key 8", "8", 1, "("),
                   key("Key 9", "9", 1, ")"), key("Key 0", "0", 1, "_"), key("Key Minus", "-", 1, "="),
                   key("Key Caret", "^", 1, "~"), key("Key Left Bracket", "[", 1, "{"),
                   key("Key Right Bracket", "]", 1, "}"), gap(1.0f), key("Key Pad 1", "1"), key("Key Pad 2", "2"),
                   key("Key Pad 3", "3")},
                  0.0f});
  rows.push_back({{dark("Key TAB", "TAB", 1.5f), key("Key Q", "Q"), key("Key W", "W"), key("Key E", "E"),
                   key("Key R", "R"), key("Key T", "T"), key("Key Y", "Y"), key("Key U", "U"), key("Key I", "I"),
                   key("Key O", "O"), key("Key P", "P"), key("Key At", "@", 1, "`"),
                   key("Key Backslash", "\\", 1, "|"), dark("Key DELETE", "DEL", 1.5f), gap(1.0f),
                   key("Key Pad 4", "4"), key("Key Pad 5", "5"), key("Key Pad 6", "6")},
                  0.0f});
  rows.push_back({{modifier("Key CTRL", "CTRL", 1.0f), dark("Key CAPS LOCK", "CAPS", 1.0f), key("Key A", "A"),
                   key("Key S", "S"), key("Key D", "D"), key("Key F", "F"), key("Key G", "G"), key("Key H", "H"),
                   key("Key J", "J"), key("Key K", "K"), key("Key L", "L"), key("Key SemiColon", ";", 1, "+"),
                   key("Key Colon", ":", 1, "*"), dark("Key ENTER", "ENTER", 2.0f), gap(1.0f), key("Key Pad 7", "7"),
                   key("Key Pad 8", "8"), key("Key Pad 9", "9")},
                  0.0f});
  rows.push_back({{modifier("Key SHIFT", "SHIFT", 2.5f), key("Key Z", "Z"), key("Key X", "X"), key("Key C", "C"),
                   key("Key V", "V"), key("Key B", "B"), key("Key N", "N"), key("Key M", "M"),
                   key("Key Comma", ",", 1, "<"), key("Key Period", ".", 1, ">"), key("Key Slash", "/", 1, "?"),
                   modifier("Key SHIFT", "SHIFT", 2.5f), gap(1.0f), key("Key Pad Asterisk", "*"),
                   key("Key Pad 0", "0"), key("Key Pad Hash", "#")},
                  0.0f});
  rows.push_back({{modifier("Key ALT", "ALT", 1.5f), key("Key SPACE", "", 8.0f), dark("Key CLEAR", "CLEAR", 1.5f),
                   gap(2.0f), key("Key Pad Period", ".")},
                  2.0f});
  return rows;
}

} // namespace vitrine::cores::dragonbeta
