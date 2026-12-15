// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The layout and legends of the Commodore CBM-II keyboard (the B128/B256 and CBM 610/620/710/720's
// full-stroke keyboard): the function keys along the top, the typing block, the cursor keys and the
// numeric keypad at the right. Controls are the names in keyboard.h.

#include "cores/cbm2/osk.h"

#include <string>
#include <utility>

namespace vitrine::cores::cbm2 {

namespace {

using emu::KeyCap;
using emu::KeyboardRow;
using emu::KeyLegend;
using Place = KeyLegend::Place;

KeyCap key(std::string control, std::string main, std::string alt = {}, float width = 1.0f) {
  KeyCap k;
  k.control = "Key " + std::move(control);
  k.label = main;
  k.width = width;
  if (!alt.empty()) {
    k.alt = std::move(alt);
    k.legends.push_back({Place::Top, alt});
  }
  k.legends.push_back({Place::Main, std::move(main)});
  return k;
}

KeyCap word(std::string control, std::string text, float width, bool sticky = false) {
  auto k = key(std::move(control), std::move(text), {}, width);
  k.modifier = true;
  k.sticky = sticky;
  return k;
}

KeyCap fkey(int n) {
  auto k = key("F" + std::to_string(n), "F" + std::to_string(n));
  k.accent = true;
  return k;
}

KeyCap gap(float width = 0.5f) {
  KeyCap k;
  k.width = width;
  return k;
}

} // namespace

std::vector<KeyboardRow> keyboard_rows() {
  // UTF-8 legends: \xC2\xA3 Ã‚Â£, \xE2\x86\x90 left arrow, \xCE\xA0 pi
  return {
      // Function row
      {{key("Esc", "ESC"), fkey(1), fkey(2), fkey(3), fkey(4), fkey(5), fkey(6), fkey(7), fkey(8), fkey(9),
        fkey(10), gap(), word("NORM/GRAPH", "NORM GRAPH", 1.0f), word("OFF/RVS", "OFF RVS", 1.0f)},
       0.0f},
      // Number row
      {{key("Pound", "\xE2\x86\x90", "\xC2\xA3"), key("1", "1", "!"), key("2", "2", "@"), key("3", "3", "#"),
        key("4", "4", "$"), key("5", "5", "%"), key("6", "6", "^"), key("7", "7", "&"), key("8", "8", "*"),
        key("9", "9", "("), key("0", "0", ")"), key("Minus", "-"), key("Equals", "=", "+"),
        word("INS/DEL", "INS DEL", 1.5f), gap(), key("KP 7", "7"), key("KP 8", "8"), key("KP 9", "9"),
        key("KP -", "-")},
       0.0f},
      // Q row
      {{word("Tab", "TAB", 1.5f), key("Q", "Q"), key("W", "W"), key("E", "E"), key("R", "R"), key("T", "T"),
        key("Y", "Y"), key("U", "U"), key("I", "I"), key("O", "O"), key("P", "P"), key("Left Bracket", "["),
        key("Right Bracket", "]"), key("Pi", "\xCF\x80"), gap(), key("KP ?", "?"), key("KP CE", "CE"),
        key("KP *", "*"), key("KP /", "/")},
       0.0f},
      // Home row
      {{word("Ctrl", "CTRL", 1.5f, true), key("A", "A"), key("S", "S"), key("D", "D"), key("F", "F"),
        key("G", "G"), key("H", "H"), key("J", "J"), key("K", "K"), key("L", "L"), key("Semicolon", ";", ":"),
        key("Apostrophe", "'", "\""), word("Return", "RETURN", 2.0f), gap(), key("KP 4", "4"), key("KP 5", "5"),
        key("KP 6", "6"), key("KP +", "+")},
       0.0f},
      // Shift row
      {{word("Left Shift", "SHIFT", 1.5f, true), key("Z", "Z"), key("X", "X"), key("C", "C"), key("V", "V"),
        key("B", "B"), key("N", "N"), key("M", "M"), key("Comma", ",", "<"), key("Period", ".", ">"),
        key("Slash", "/", "?"), word("Right Shift", "SHIFT", 1.5f, true), gap(), key("KP 1", "1"),
        key("KP 2", "2"), key("KP 3", "3"), word("KP Enter", "ENTER", 1.0f)},
       0.0f},
      // Bottom row: the Commodore key, cursor cluster, space bar and the rest of the keypad
      {{word("C=", "C=", 1.0f, true), word("Shift Lock", "SHIFT LOCK", 1.0f), word("CLR/HOME", "CLR HOME", 1.0f), word("RUN/STOP", "RUN STOP", 1.0f),
        key("Up Arrow", "\xE2\x86\x91"), key("Left Arrow", "\xE2\x86\x90"), key("Down Arrow", "\xE2\x86\x93"),
        key("Right Arrow", "\xE2\x86\x92"), key("Space", "SPACE", "", 4.0f), key("KP 0", "0"), key("KP .", "."),
        key("KP 00", "00")},
       0.0f},
  };
}

} // namespace vitrine::cores::cbm2
