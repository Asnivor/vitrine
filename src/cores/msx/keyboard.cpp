// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/msx/keyboard.h"

namespace vitrine::cores::msx {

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

KeyCap gap(float width) {
  KeyCap k;
  k.width = width;
  return k;
}

KeyCap fkey(const char* control, const char* label, const char* alt = "", float width = 1.0f) {
  KeyCap k = key(control, label, alt, width);
  k.modifier = true;
  return k;
}

// a function key: F1-F5, with F6-F10 (shifted) small above
KeyCap function(const char* control, const char* label, const char* shifted) {
  KeyCap k = fkey(control, label, shifted, 1.6f);
  k.accent = true;
  return k;
}

KeyCap sticky(const char* control, const char* label, float width) {
  KeyCap k = fkey(control, label, "", width);
  k.sticky = true;
  return k;
}

} // namespace

std::vector<emu::KeyboardRow> keyboard_rows(Layout layout, bool pause) {
  const bool jp = layout == Layout::Japanese;
  std::vector<emu::KeyboardRow> rows(6);
  rows[0].keys = {function("Key F1", "F1", "F6"),
                  function("Key F2", "F2", "F7"),
                  function("Key F3", "F3", "F8"),
                  function("Key F4", "F4", "F9"),
                  function("Key F5", "F5", "F10"),
                  gap(0.5f),
                  fkey("Key Select", "SELECT", "", 1.25f),
                  fkey("Key Stop", "STOP", "", 1.25f),
                  gap(0.5f),
                  fkey("Key Home", "HOME", "CLS"),
                  fkey("Key Ins", "INS"),
                  fkey("Key Del", "DEL")};
  if (pause) {
    // (in the gap after STOP, where the FS-A1ST has it)
    rows[0].keys[8] = fkey("Key Pause", "PAUSE", "", 1.25f);
  }
  rows[1].keys = {fkey("Key Esc", "ESC"),
                  key("Key 1", "1", "!"),
                  key("Key 2", "2", jp ? "\"" : "@"),
                  key("Key 3", "3", "#"),
                  key("Key 4", "4", "$"),
                  key("Key 5", "5", "%"),
                  key("Key 6", "6", jp ? "&" : "^"),
                  key("Key 7", "7", jp ? "'" : "&"),
                  key("Key 8", "8", jp ? "(" : "*"),
                  key("Key 9", "9", jp ? ")" : "("),
                  key("Key 0", "0", jp ? "" : ")"),
                  key("Key Minus", "-", jp ? "=" : "_"),
                  jp ? key("Key Equals", "^", "~") : key("Key Equals", "=", "+"),
                  jp ? key("Key Backslash", "\xC2\xA5", "|") : key("Key Backslash", "\\", "|"),
                  fkey("Key BS", "BS")};
  rows[2].keys = {fkey("Key Tab", "TAB", "", 1.5f),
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
                  jp ? key("Key Left Bracket", "@", "`") : key("Key Left Bracket", "[", "{"),
                  jp ? key("Key Right Bracket", "[", "{") : key("Key Right Bracket", "]", "}"),
                  fkey("Key Return", "RETURN", "", 1.5f)};
  rows[3].keys = {sticky("Key Ctrl", "CTRL", 1.75f),
                  key("Key A", "A"),
                  key("Key S", "S"),
                  key("Key D", "D"),
                  key("Key F", "F"),
                  key("Key G", "G"),
                  key("Key H", "H"),
                  key("Key J", "J"),
                  key("Key K", "K"),
                  key("Key L", "L"),
                  key("Key Semicolon", ";", jp ? "+" : ":"),
                  jp ? key("Key Quote", ":", "*") : key("Key Quote", "'", "\""),
                  jp ? key("Key Backquote", "]", "}") : key("Key Backquote", "`", "~"),
                  gap(1.25f)};
  rows[4].keys = {sticky("Key Shift", "SHIFT", 2.25f),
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
                  jp ? key("Key Dead", "_", "") : key("Key Dead", "DEAD", ""),
                  sticky("Key Shift", "SHIFT", 1.0f),
                  gap(0.25f),
                  fkey("Key Up", "\xE2\x86\x91")};
  rows[5].keys = {gap(1.0f),
                  fkey("Key Caps", "CAPS", "", 1.25f),
                  sticky("Key Graph", "GRAPH", 1.25f),
                  key("Key Space", "", "", 7.0f),
                  sticky("Key Code", jp ? "KANA" : "CODE", 1.25f),
                  gap(1.5f),
                  fkey("Key Left", "\xE2\x86\x90"),
                  fkey("Key Down", "\xE2\x86\x93"),
                  fkey("Key Right", "\xE2\x86\x92")};
  return rows;
}

} // namespace vitrine::cores::msx
