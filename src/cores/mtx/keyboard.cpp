// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/mtx/keyboard.h"

#include <string>

namespace vitrine::cores::mtx {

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

// A key of the editing pad: its function large, its digit small above it (as printed).
KeyCap pad(const char* control, const char* digit, const char* function) {
  KeyCap k;
  k.control = control;
  k.label = function;
  k.alt = digit;
  k.accent = true;
  k.legends = {{KeyLegend::Place::Top, digit}, {KeyLegend::Place::Main, function}};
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

std::vector<emu::KeyboardRow> keyboard_rows() {
  std::vector<emu::KeyboardRow> rows(5);
  rows[0].keys = {fkey("Key ESC", "ESC"),      key("Key 1", "1", "!"),        key("Key 2", "2", "\""),
                  key("Key 3", "3", "#"),       key("Key 4", "4", "$"),        key("Key 5", "5", "%"),
                  key("Key 6", "6", "&"),       key("Key 7", "7", "'"),        key("Key 8", "8", "("),
                  key("Key 9", "9", ")"),       key("Key 0", "0"),             key("Key Minus", "-", "="),
                  key("Key Caret", "^", "~"),   key("Key Backslash", "\\", "|"), fkey("Key BS", "BS"),
                  gap(0.5f),                    pad("Key Page", "7", "PAGE"),  pad("Key EOL", "8", "EOL"),
                  pad("Key BRK", "9", "BRK"),   gap(0.5f),                     fkey("Key F1", "F1"),
                  fkey("Key F5", "F5")};
  rows[1].keys = {fkey("Key CTRL", "CTRL", 1.5f), key("Key Q", "Q"), key("Key W", "W"), key("Key E", "E"),
                  key("Key R", "R"), key("Key T", "T"), key("Key Y", "Y"), key("Key U", "U"), key("Key I", "I"),
                  key("Key O", "O"), key("Key P", "P"), key("Key At", "@", "`"), key("Key Left Bracket", "[", "{"),
                  fkey("Key Line Feed", "LINE FEED", 1.5f), gap(0.5f), pad("Key TAB", "4", "TAB"),
                  pad("Key Up", "5", "\xE2\x86\x91"), pad("Key DEL", "6", "DEL"), gap(0.5f), fkey("Key F2", "F2"),
                  fkey("Key F6", "F6")};
  rows[2].keys = {fkey("Key Alpha Lock", "ALPHA LOCK", 1.75f), key("Key A", "A"), key("Key S", "S"),
                  key("Key D", "D"), key("Key F", "F"), key("Key G", "G"), key("Key H", "H"), key("Key J", "J"),
                  key("Key K", "K"), key("Key L", "L"), key("Key Semicolon", ";", "+"), key("Key Colon", ":", "*"),
                  key("Key Right Bracket", "]", "}"), fkey("Key RET", "RET", 1.25f), gap(0.5f),
                  pad("Key Left", "1", "\xE2\x86\x90"), pad("Key Home", "2", "HOME"),
                  pad("Key Right", "3", "\xE2\x86\x92"), gap(0.5f), fkey("Key F3", "F3"), fkey("Key F7", "F7")};
  rows[3].keys = {shift("Key Left Shift", "SHIFT", 2.25f), key("Key Z", "Z"), key("Key X", "X"), key("Key C", "C"),
                  key("Key V", "V"), key("Key B", "B"), key("Key N", "N"), key("Key M", "M"),
                  key("Key Comma", ",", "<"), key("Key Period", ".", ">"), key("Key Slash", "/", "?"),
                  key("Key Underscore", "_"), shift("Key Right Shift", "SHIFT", 1.75f), gap(0.5f),
                  pad("Key INS", "0", "INS"), pad("Key Down", ".", "\xE2\x86\x93"), pad("Key CLS", "ENT", "CLS"),
                  gap(0.5f), fkey("Key F4", "F4"), fkey("Key F8", "F8")};
  rows[4].keys = {gap(2.0f), fkey("Reset", "", 1.25f), key("Key Space", "", "", 7.0f), fkey("Reset", "", 1.25f)};
  return rows;
}

} // namespace vitrine::cores::mtx
