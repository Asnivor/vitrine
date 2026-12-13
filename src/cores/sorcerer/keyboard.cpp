// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/sorcerer/keyboard.h"

#include <string>

namespace vitrine::cores::sorcerer {

namespace {

using emu::KeyCap;
using emu::KeyLegend;

KeyCap key(const char* control, const char* label, const char* alt = "", float width = 1.0f) {
  KeyCap k;
  k.control = control;
  k.label = label;
  k.alt = alt;
  k.width = width;
  return k;
}

KeyCap gap(float width) {
  KeyCap k;
  k.width = width;
  return k;
}

KeyCap modifier(const char* control, const char* label, float width = 1.0f) {
  KeyCap k = key(control, label, "", width);
  k.modifier = true;
  return k;
}

KeyCap shift(const char* control, const char* label, float width) {
  KeyCap k = key(control, label, "", width);
  k.sticky = true;
  k.modifier = true;
  return k;
}

// A key of the calculator pad: its digit large, its function above it.
KeyCap pad(const char* control, const char* digit, const char* function = "") {
  KeyCap k;
  k.control = control;
  k.label = digit;
  k.alt = function;
  k.accent = true;
  if (function[0] != '\0') {
    k.legends = {{KeyLegend::Place::Top, function}, {KeyLegend::Place::Main, digit}};
  }
  return k;
}

} // namespace

std::vector<emu::KeyboardRow> keyboard_rows() {
  // As on the machine: four control keys above the main block (GRAPHIC, CTRL, SHIFT LOCK, STOP), then the
  // typewriter block with LINE FEED, RETURN and the rub-out key at its right, and the calculator pad.
  std::vector<emu::KeyboardRow> rows(5);
  rows[0].keys = {modifier("Key Graphic", "GRAPHIC", 2.0f),
                  modifier("Key Control", "CTRL", 1.5f),
                  modifier("Key Shift Lock", "SHIFT LOCK", 2.0f),
                  modifier("Key Stop", "STOP", 1.5f),
                  gap(0.5f),
                  key("Key 1", "1", "!"),
                  key("Key 2", "2", "\""),
                  key("Key 3", "3", "#"),
                  key("Key 4", "4", "$"),
                  key("Key 5", "5", "%"),
                  key("Key 6", "6", "&"),
                  key("Key 7", "7", "'"),
                  key("Key 8", "8", "("),
                  key("Key 9", "9", ")"),
                  key("Key 0", "0"),
                  gap(0.5f),
                  pad("Key Pad 7", "7"),
                  pad("Key Pad 8", "8"),
                  pad("Key Pad 9", "9"),
                  pad("Key Pad Slash", "/")};
  rows[1].keys = {key("Key Q", "Q"),
                  key("Key W", "W"),
                  key("Key E", "E"),
                  key("Key R", "R"),
                  key("Key T", "T"),
                  key("Key Y", "Y"),
                  key("Key U", "U"),
                  key("Key I", "I"),
                  key("Key O", "O"),
                  key("Key P", "P"),
                  key("Key Minus", "-", "="),
                  key("Key Caret", "^", "~"),
                  key("Key At", "@", "`"),
                  modifier("Key Line Feed", "LINE FEED", 1.5f),
                  gap(0.5f),
                  pad("Key Pad 4", "4"),
                  pad("Key Pad 5", "5"),
                  pad("Key Pad 6", "6"),
                  pad("Key Pad Star", "*")};
  rows[2].keys = {modifier("Key Select", "SEL", 1.25f),
                  key("Key A", "A"),
                  key("Key S", "S"),
                  key("Key D", "D"),
                  key("Key F", "F"),
                  key("Key G", "G"),
                  key("Key H", "H"),
                  key("Key J", "J"),
                  key("Key K", "K"),
                  key("Key L", "L"),
                  key("Key Semicolon", ";", "+"),
                  key("Key Colon", ":", "*"),
                  key("Key Return", "RETURN", "", 2.0f),
                  gap(0.5f),
                  pad("Key Pad 1", "1"),
                  pad("Key Pad 2", "2"),
                  pad("Key Pad 3", "3"),
                  pad("Key Pad Minus", "-")};
  rows[3].keys = {shift("Key Shift", "SHIFT", 2.25f),
                  key("Key Z", "Z"),
                  key("Key X", "X"),
                  key("Key C", "C"),
                  key("Key V", "V"),
                  key("Key B", "B"),
                  key("Key N", "N"),
                  key("Key M", "M"),
                  key("Key Comma", ",", "<"),
                  key("Key Period", ".", ">"),
                  key("Key Slash", "/", "?"),
                  key("Key Left Bracket", "[", "{"),
                  key("Key Right Bracket", "]", "}"),
                  key("Key Underscore", "_ Rub"),
                  gap(0.5f),
                  pad("Key Pad 0", "0"),
                  pad("Key Pad Period", "."),
                  pad("Key Pad Equals", "="),
                  pad("Key Pad Plus", "+")};
  rows[4].keys = {key("Key Skip", "SKIP", "", 1.5f), key("Key Repeat", "REPEAT", "", 1.5f),
                  key("Key Clear", "CLEAR", "", 1.5f), key("Key Backslash", "\\", "|"), key("Key Space", "", "", 6.0f)};
  return rows;
}

} // namespace vitrine::cores::sorcerer
