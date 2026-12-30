// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Robbbert
// Derived from: MAME @ db241df3f0
//               src/mame/ausnz/mbee.cpp, mbee.h, mbee_m.cpp, mbee_v.cpp and src/lib/formats/mbee_cas.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/microbee/keyboard.h"

namespace vitrine::cores::microbee {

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

KeyCap shift(const char* control, const char* label, float width) {
  KeyCap k = key(control, label, "", width);
  k.sticky = true;
  k.modifier = true;
  return k;
}

KeyCap special(const char* control, const char* label, float width = 1.0f) {
  KeyCap k = key(control, label, "", width);
  k.modifier = true;
  return k;
}

} // namespace

// As a photograph of a 64K one shows it (docs/microbee.md), with the cursor keys of the later machines beside the space
// bar.
std::vector<emu::KeyboardRow> keyboard_rows() {
  std::vector<emu::KeyboardRow> rows(5);
  rows[0].indent = 0.5f;
  rows[0].keys = {
      special("Key Escape", "ESC"), key("Key 1", "1", "!"),     key("Key 2", "2", "\""),
      key("Key 3", "3", "#"),       key("Key 4", "4", "$"),     key("Key 5", "5", "%"),
      key("Key 6", "6", "&"),       key("Key 7", "7", "'"),     key("Key 8", "8", "("),
      key("Key 9", "9", ")"),       key("Key 0", "0"),          key("Key Colon", ":", "*"),
      key("Key Minus", "-", "="),   key("Key Caret", "^", "~"), special("Key Backspace", "BACK SPACE", 1.5f)};
  rows[1].indent = 0.9f;
  rows[1].keys = {special("Key Tab", "TAB"),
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
                  key("Key Left Bracket", "[", "{"),
                  key("Key Right Bracket", "]", "}"),
                  special("Key Linefeed", "LINE FEED"),
                  special("Key Return", "RETURN", 1.5f)};
  rows[2].indent = 0.25f;
  rows[2].keys = {shift("Key Ctrl", "CTRL", 1.0f),
                  special("Key Lock", "LOCK"),
                  key("Key A", "A"),
                  key("Key S", "S"),
                  key("Key D", "D"),
                  key("Key F", "F"),
                  key("Key G", "G", "BEL"),
                  key("Key H", "H"),
                  key("Key J", "J"),
                  key("Key K", "K"),
                  key("Key L", "L"),
                  key("Key Semicolon", ";", "+"),
                  key("Key At", "@", "`"),
                  key("Key Backslash", "\\", "|"),
                  special("Key Delete", "DEL"),
                  special("Key Break", "BREAK")};
  rows[3].indent = 0.9f;
  rows[3].keys = {shift("Key Shift", "SHIFT", 1.75f),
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
                  shift("Key Shift", "SHIFT", 1.75f),
                  special("Reset", "RESET")};
  rows[4].indent = 3.5f;
  rows[4].keys = {key("Key Space", "", "", 8.5f),      key("", "", "", 0.5f),
                  special("Key Left", "\xE2\x86\x90"), special("Key Down", "\xE2\x86\x93"),
                  special("Key Up", "\xE2\x86\x91"),   special("Key Right", "\xE2\x86\x92")};
  rows[4].keys.front().modifier = true;
  return rows;
}

std::map<std::string, std::string> default_bindings() {
  std::map<std::string, std::string> b{
      {"Key Escape", "Escape"},
      {"Key Backspace", "Backspace"},
      {"Key Tab", "Tab"},
      {"Key Return", "Return"},
      {"Key Space", "Space"},
      {"Key Delete", "Delete"},
      {"Key Lock", "CapsLock"},
      {"Key Linefeed", "Page Down"},
      {"Key Break", "Pause"},
      {"Key Shift", "Left Shift, Right Shift"},
      {"Key Ctrl", "Left Ctrl, Right Ctrl"},
      {"Key Up", "Up"},
      {"Key Down", "Down"},
      {"Key Left", "Left"},
      {"Key Right", "Right"},
      {"Key Minus", "-"},
      {"Key At", "`"},
      {"Key Left Bracket", "["},
      {"Key Right Bracket", "]"},
      {"Key Backslash", "\\"},
      {"Key Caret", "="},
      {"Key Semicolon", ";"},
      {"Key Colon", "'"},
      {"Key Comma", ","},
      {"Key Period", "."},
      {"Key Slash", "/"},
  };
  for (char c = '0'; c <= '9'; ++c) {
    b[std::string("Key ") + c] = std::string(1, c);
  }
  for (char c = 'A'; c <= 'Z'; ++c) {
    b[std::string("Key ") + c] = std::string(1, c);
  }
  return b;
}

} // namespace vitrine::cores::microbee
