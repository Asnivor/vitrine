// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pcw/keyboard.h"

#include <string>

namespace vitrine::cores::pcw {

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

// A grey key: the editing and function keys.
KeyCap fkey(const char* control, const char* label, float width = 1.0f) {
  KeyCap k = key(control, label, "", width);
  k.modifier = true;
  return k;
}

KeyCap shift(const char* control, const char* label, float width) {
  KeyCap k = fkey(control, label, width);
  k.sticky = true;
  return k;
}

// A key of the cursor pad: its function is large and its digit or point is small in a corner.
KeyCap pad(const char* control, const char* digit, const char* function) {
  KeyCap k = key(control, function);
  k.accent = true;
  k.legends = {{KeyLegend::Place::Main, function}};
  if (digit != nullptr) {
    k.legends.insert(k.legends.begin(), {KeyLegend::Place::Top, digit});
  }
  return k;
}

} // namespace

// The 8256's layout: the main block with EXIT and PTR at its left, STOP and SHIFT LOCK, [+] and [-] either side of
// the space bar with ALT and EXTRA beyond them; to its right the four function keys, CUT, COPY, PASTE and CAN, and
// the cursor pad. The shifted legends are those CP/M's UK key table types. The 8256/8512/9256/9512 keytop drawings
// give the cursor-pad legends (John Elliott's drawings at seasip.info).
std::vector<emu::KeyboardRow> keyboard_rows() {
  std::vector<emu::KeyboardRow> rows(5);
  rows[0].keys = {fkey("Key Exit", "EXIT"),      key("Key 1", "1", "!"),       key("Key 2", "2", "\""),
                  key("Key 3", "3", "\xC2\xA3"), key("Key 4", "4", "$"),       key("Key 5", "5", "%"),
                  key("Key 6", "6", "'"),        key("Key 7", "7", "&"),       key("Key 8", "8", "*"),
                  key("Key 9", "9", "("),        key("Key 0", "0", ")"),       key("Key Minus", "-", "_"),
                  key("Key Equals", "=", "+"),   key("Key Half", "\xC2\xBD", "@"),
                  fkey("Key Del Left", "\xE2\x86\x90" "DEL", 1.5f), gap(0.5f), fkey("Key f1/f2", "f1 f2"),
                  fkey("Key Cut", "CUT"),        gap(0.25f),                   pad("Key Pad 7", "7", "EXCH\nFIND"),
                  pad("Key Pad 8", "8", "DOC\nPAGE"), pad("Key Pad 9", "9", "UNIT\nPARA")};
  rows[1].keys = {fkey("Key Ptr", "PTR"),        fkey("Key Tab", "TAB", 1.5f), key("Key Q", "Q"),
                  key("Key W", "W"),            key("Key E", "E"),            key("Key R", "R"),
                  key("Key T", "T"),            key("Key Y", "Y"),            key("Key U", "U"),
                  key("Key I", "I"),            key("Key O", "O"),            key("Key P", "P"),
                  key("Key Left Bracket", "[", "{"), key("Key Right Bracket", "]", "}"),
                  fkey("Key Del Right", "DEL\xE2\x86\x92", 1.0f), gap(0.5f), fkey("Key f3/f4", "f3 f4"),
                  fkey("Key Copy", "COPY"),     gap(0.25f),                   pad("Key Pad 4", "4", "LINE\nEOL"),
                  pad("Key Pad 5", "5", "\xE2\x86\x91"), pad("Key Pad 6", "6", "WORD\nCHAR")};
  rows[2].keys = {fkey("Key Stop", "STOP"),      fkey("Key Shift Lock", "SHIFT LOCK", 1.75f), key("Key A", "A"),
                  key("Key S", "S"),            key("Key D", "D"),            key("Key F", "F"),
                  key("Key G", "G"),            key("Key H", "H"),            key("Key J", "J"),
                  key("Key K", "K"),            key("Key L", "L"),            key("Key Semicolon", ";", ":"),
                  key("Key Hash", "#", ">"),    fkey("Key Return", "RETURN", 1.75f), gap(0.5f),
                  fkey("Key f5/f6", "f5 f6"),   fkey("Key Paste", "PASTE"),   gap(0.25f),
                  pad("Key Pad 1", "1", "\xE2\x86\x90"), pad("Key Pad 2", "2", "GRID"),
                  pad("Key Pad 3", "3", "\xE2\x86\x92")};
  rows[3].keys = {gap(1.0f),                    shift("Key Shift", "SHIFT", 1.25f), key("Key Section", "\xC2\xA7", "<"),
                  key("Key Z", "Z"),            key("Key X", "X"),            key("Key C", "C"),
                  key("Key V", "V"),            key("Key B", "B"),            key("Key N", "N"),
                  key("Key M", "M"),            key("Key Comma", ","),        key("Key Period", "."),
                  key("Key Slash", "/", "?"),   shift("Key Shift", "SHIFT", 2.0f), gap(0.5f),
                  fkey("Key f7/f8", "f7 f8"),   fkey("Key Can", "CAN"),       gap(0.25f),
                  pad("Key Pad 0", "0", "RELAY"), pad("Key Pad Period", nullptr, "\xE2\x86\x93"),
                  fkey("Key Enter", "ENTER")};
  rows[4].keys = {gap(1.0f), shift("Key Alt", "ALT", 1.5f), fkey("Key Plus Box", "[+]", 1.5f),
                  key("Key Space", "", "", 7.0f), fkey("Key Minus Box", "[-]", 1.5f), fkey("Key Extra", "EXTRA", 1.5f)};
  return rows;
}

} // namespace vitrine::cores::pcw
