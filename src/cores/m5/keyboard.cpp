// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/m5/keyboard.h"

#include <string>

namespace vitrine::cores::m5 {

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

KeyCap fkey(const char* control, const char* label, float width = 1.0f) {
  KeyCap k = key(control, label, "", width);
  k.modifier = true;
  return k;
}

KeyCap shift(const char* control, float width) {
  KeyCap k = key(control, "SHIFT", "", width);
  k.sticky = true;
  k.modifier = true;
  return k;
}

// A cursor key: the M5 prints the arrow beside the key's own symbol (@ ; : and /).
KeyCap cursor(const char* control, const char* label, const char* arrow) {
  KeyCap k = key(control, label);
  k.legends = {{KeyLegend::Place::Main, label}, {KeyLegend::Place::Top, arrow}};
  return k;
}

} // namespace

std::vector<emu::KeyboardRow> keyboard_rows() {
  std::vector<emu::KeyboardRow> rows(5);
  rows[0].keys = {key("Key 1", "1", "!"),       key("Key 2", "2", "\""),      key("Key 3", "3", "#"),
                  key("Key 4", "4", "$"),       key("Key 5", "5", "%"),       key("Key 6", "6", "&"),
                  key("Key 7", "7", "'"),       key("Key 8", "8", "("),       key("Key 9", "9", ")"),
                  key("Key 0", "0")};
  rows[1].keys = {key("Key Q", "Q"), key("Key W", "W"), key("Key E", "E"), key("Key R", "R"),
                  key("Key T", "T"), key("Key Y", "Y"), key("Key U", "U"), key("Key I", "I"),
                  key("Key O", "O"), key("Key P", "P"), cursor("Key At", "@", "\xE2\x86\x91")};
  rows[2].keys = {key("Key A", "A"), key("Key S", "S"), key("Key D", "D"), key("Key F", "F"),
                  key("Key G", "G"), key("Key H", "H"), key("Key J", "J"), key("Key K", "K"),
                  key("Key L", "L"), cursor("Key Semicolon", ";", "\xE2\x86\x90"),
                  cursor("Key Colon", ":", "\xE2\x86\x92")};
  rows[3].keys = {shift("Key Left Shift", 1.5f), key("Key Z", "Z"), key("Key X", "X"), key("Key C", "C"),
                  key("Key V", "V"), key("Key B", "B"), key("Key N", "N"), key("Key M", "M"),
                  key("Key Comma", ",", "<"), cursor("Key Period", ".", ">"),
                  cursor("Key Slash", "/", "\xE2\x86\x93"), shift("Key Right Shift", 1.5f)};
  rows[4].keys = {fkey("Key Ctrl", "CTRL", 1.5f), fkey("Key Func", "FUNC", 1.5f),
                  key("Key Left Bracket", "[", "{"), key("Key Right Bracket", "]", "}"),
                  key("Key Underscore", "_", "^"), key("Key Backslash", "\\", "|"),
                  key("Key Space", "SPACE", "", 4.0f), fkey("Key Return", "RETURN", 1.5f)};
  return rows;
}

} // namespace vitrine::cores::m5
