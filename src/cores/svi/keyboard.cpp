// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/svi/keyboard.h"

namespace vitrine::cores::svi {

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

std::vector<emu::KeyboardRow> keyboard_rows(Layout layout) {
  std::vector<emu::KeyboardRow> rows(6);
  rows[0].keys = {function("Key F1", "F1", "F6"),
                  function("Key F2", "F2", "F7"),
                  function("Key F3", "F3", "F8"),
                  function("Key F4", "F4", "F9"),
                  function("Key F5", "F5", "F10"),
                  gap(0.5f),
                  fkey("Key Select", "SELECT", "", 1.25f),
                  fkey("Key Print", "PRINT", "", 1.25f),
                  gap(0.5f),
                  fkey("Key Home", "CLS/HM", "HOME"),
                  fkey("Key Ins", "INS"),
                  fkey("Key Del", "DEL")};
  rows[1].keys = {fkey("Key Esc", "ESC"),
                  key("Key 1", "1", "!"),
                  key("Key 2", "2", "\""),
                  key("Key 3", "3", "#"),
                  key("Key 4", "4", "$"),
                  key("Key 5", "5", "%"),
                  key("Key 6", "6", "&"),
                  key("Key 7", "7", "'"),
                  key("Key 8", "8", "("),
                  key("Key 9", "9", ")"),
                  key("Key 0", "0", ""),
                  key("Key Minus", "-", "_"),
                  key("Key Equals", "=", "+"),
                  fkey("Key Backspace", "BS")};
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
                  key("Key Colon", ":", ";"),
                  key("Key Quote", "'", "\""),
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
                  key("Key Slash", "/", "?"),
                  sticky("Key Graph", "GRAPH", 1.5f)};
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
                  key("Key Left Bracket", "[", "{"),
                  key("Key Right Bracket", "]", "}"),
                  sticky("Key Code", "CODE", 1.25f),
                  sticky("Key Shift", "SHIFT", 1.0f),
                  gap(0.25f),
                  fkey("Key Up", "\xE2\x86\x91")};
  rows[5].keys = {gap(0.5f),
                  fkey("Key Caps", "CAPS", "", 1.25f),
                  sticky("Key Ctrl", "CTRL", 1.0f),
                  key("Key Space", "", "", 6.0f),
                  key("Key Backslash", "\\", "~"),
                  gap(0.5f),
                  fkey("Key Left", "\xE2\x86\x90"),
                  fkey("Key Down", "\xE2\x86\x93"),
                  fkey("Key Right", "\xE2\x86\x92")};
  if (layout == Layout::Svi328) {
    rows.emplace_back(); // the keypad's four rows (6-9; rows 0-5 are above)
    rows.emplace_back();
    rows.emplace_back();
    rows.emplace_back();
    rows[6].keys = {gap(9.0f),
                    fkey("Key Pad 7", "7"),
                    fkey("Key Pad 8", "8"),
                    fkey("Key Pad 9", "9"),
                    fkey("Key Pad /", "/")};
    rows[7].keys = {gap(9.0f),
                    fkey("Key Pad 4", "4"),
                    fkey("Key Pad 5", "5"),
                    fkey("Key Pad 6", "6"),
                    fkey("Key Pad *", "*")};
    rows[8].keys = {gap(9.0f),
                    fkey("Key Pad 1", "1"),
                    fkey("Key Pad 2", "2"),
                    fkey("Key Pad 3", "3"),
                    fkey("Key Pad -", "-")};
    rows[9].keys = {gap(9.0f),
                    fkey("Key Pad 0", "0"),
                    fkey("Key Pad ,", ","),
                    fkey("Key Pad Enter", "ENTER"),
                    fkey("Key Pad +", "+")};
  }
  return rows;
}

} // namespace vitrine::cores::svi
