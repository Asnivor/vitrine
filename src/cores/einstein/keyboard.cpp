// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/einstein/keyboard.h"

#include <string>

namespace vitrine::cores::einstein {

namespace {

using emu::KeyCap;

KeyCap key(const char* control, const char* label, const char* alt = "", float width = 1.0f) {
  KeyCap k;
  k.control = control;
  k.label = label;
  k.alt = alt;
  k.width = width;
  return k;
}

KeyCap fkey(const char* control, const char* label, float width = 1.0f) {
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

} // namespace

std::vector<emu::KeyboardRow> keyboard_rows(bool einstein256) {
  std::vector<emu::KeyboardRow> rows(6);
  rows[0].keys = {fkey("Key Esc", "ESC"),        key("Key 1", "1", "!"),
                  key("Key 2", "2", "\""),       key("Key 3", "3", "#"),
                  key("Key 4", "4", "$"),        key("Key 5", "5", "%"),
                  key("Key 6", "6", "&"),        key("Key 7", "7", "'"),
                  key("Key 8", "8", "("),        key("Key 9", "9", ")"),
                  key("Key 0", "0", "@"),        key("Key Minus", "-", "\xA3"),
                  key("Key Equals", "=", "-"),   key("Key Backslash", "\\", "|"),
                  fkey("Key Break", "BREAK")};
  rows[1].keys = {key("Key Tab", "TAB", "", 1.5f), key("Key Q", "Q"), key("Key W", "W"), key("Key E", "E"),
                  key("Key R", "R"),               key("Key T", "T"), key("Key Y", "Y"), key("Key U", "U"),
                  key("Key I", "I"),               key("Key O", "O"), key("Key P", "P"),
                  key("Key Left", "\xE2\x86\x90"), key("Key Right", "\xE2\x86\x92")};
  const char* lock = einstein256 ? "ALPHA LOCK" : "CAPS LOCK";
  rows[2].keys = {key("Key Caps Lock", lock, "", 1.75f), key("Key A", "A"), key("Key S", "S"),
                  key("Key D", "D"),                           key("Key F", "F"), key("Key G", "G"),
                  key("Key H", "H"),                           key("Key J", "J"), key("Key K", "K"),
                  key("Key L", "L"),                           key("Key Semicolon", ";", "+"),
                  key("Key Colon", ":", "*"),                  fkey("Key Enter", "ENTER", 1.5f)};
  rows[3].keys = {shift("Key Shift", "SHIFT", 2.25f), key("Key Z", "Z"),
                  key("Key X", "X"),                 key("Key C", "C"),
                  key("Key V", "V"),                 key("Key B", "B"),
                  key("Key N", "N"),                 key("Key M", "M"),
                  key("Key Comma", ",", "<"),        key("Key Period", ".", ">"),
                  key("Key Slash", "/", "?"),        key("Key Up", "\xE2\x86\x91"),
                  key("Key Down", "\xE2\x86\x93")};
  rows[4].keys = {fkey("Key Graph", "GRAPH"), fkey("Key Ctrl", "CTRL", 1.5f),
                  key("Key Space", "", "", 7.0f), key("Key Delete", "DELETE", "", 1.5f)};
  rows[5].keys = {fkey("Key F0", "F0"), fkey("Key F1", "F1"), fkey("Key F2", "F2"), fkey("Key F3", "F3"),
                  fkey("Key F4", "F4"), fkey("Key F5", "F5"), fkey("Key F6", "F6"), fkey("Key F7", "F7")};
  return rows;
}

} // namespace vitrine::cores::einstein
