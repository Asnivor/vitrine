// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The layout and legends are read from a photograph of a SAM Coupé (Simon Owen's, Wikimedia Commons,
// CC BY-SA 3.0): the shifted symbol printed above the character, words on the grey keys.

#include "cores/samcoupe/keyboard.h"

#include <string>
#include <utility>

namespace vitrine::cores::sam {

namespace {

using emu::KeyCap;
using emu::KeyLegend;
using emu::KeyboardRow;
using Place = KeyLegend::Place;

constexpr float kGap = 0.25f;  // between the main block and the F-key block

KeyCap key(std::string control, std::string main, std::string above = {}, float width = 1.0f) {
  KeyCap k;
  k.control = "Key " + std::move(control);
  k.label = main;
  k.width = width;
  if (!above.empty()) {
    k.legends.push_back({Place::Top, std::move(above)});
  }
  k.legends.push_back({Place::Main, std::move(main)});
  return k;
}

// a grey key with a word on it
KeyCap word(std::string control, std::string text, float width, bool sticky = false) {
  auto k = key(std::move(control), std::move(text), {}, width);
  k.modifier = true;
  k.sticky = sticky;
  return k;
}

KeyCap gap() {
  KeyCap k;
  k.width = kGap;
  return k;
}

KeyboardRow row(std::initializer_list<KeyCap> keys) { return {std::vector<KeyCap>(keys), 0.0f}; }

} // namespace

std::vector<KeyboardRow> keyboard_rows() {
  // \xE2\x86\x91 up arrow; \xC2\xA3 pound; \xC2\xA9 copyright; cursor arrows as on the keys
  return {
      row({word("Escape", "ESC", 1.0f), key("1", "1", "!"), key("2", "2", "@"), key("3", "3", "#"), key("4", "4", "$"),
           key("5", "5", "%"), key("6", "6", "&"), key("7", "7", "'"), key("8", "8", "("), key("9", "9", ")"),
           key("0", "0", "~"), key("Minus", "-", "/"), key("Plus", "+", "*"), word("Delete", "DELETE", 1.5f), gap(),
           key("F7", "F7"), key("F8", "F8"), key("F9", "F9")}),
      row({word("Tab", "TAB", 1.5f), key("Q", "Q", "<"), key("W", "W", ">"), key("E", "E"), key("R", "R", "["),
           key("T", "T", "]"), key("Y", "Y"), key("U", "U"), key("I", "I"), key("O", "O"), key("P", "P"),
           key("Equals", "=", "_"), key("Quote", "\"", "\xC2\xA9"), word("Return", "", 1.0f), gap(), key("F4", "F4"),
           key("F5", "F5"), key("F6", "F6")}),
      row({word("Caps", "CAPS", 1.75f), key("A", "A"), key("S", "S"), key("D", "D"), key("F", "F", "{"),
           key("G", "G", "}"), key("H", "H", "\xE2\x86\x91"), key("J", "J"), key("K", "K"), key("L", "L", "\xC2\xA3"),
           key("Semicolon", ";"), key("Colon", ":"), word("Return", "RETURN", 1.75f), gap(), key("F1", "F1"),
           key("F2", "F2"), key("F3", "F3")}),
      row({word("Shift", "SHIFT", 2.25f, true), key("Z", "Z"), key("X", "X", "?"), key("C", "C"), key("V", "V"),
           key("B", "B"), key("N", "N"), key("M", "M"), key("Comma", ","), key("Period", "."), key("Inv", "INV", "\\"),
           word("Shift", "SHIFT", 2.25f, true), gap(), key("F0", "F0"), key("Up", "\xE2\x86\x91"), key("Period", ".")}),
      row({word("Symbol", "SYMBOL", 1.75f, true), word("Cntrl", "CNTRL", 1.5f, true), key("Space", "", {}, 8.0f),
           word("Edit", "EDIT", 1.5f), word("Symbol", "SYMBOL", 1.75f, true), gap(), key("Left", "\xE2\x86\x90"),
           key("Down", "\xE2\x86\x93"), key("Right", "\xE2\x86\x92")}),
  };
}

} // namespace vitrine::cores::sam
