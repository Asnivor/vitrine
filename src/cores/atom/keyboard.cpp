// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Acorn Atom's keyboard: its matrix (from MAME's atom driver input ports, itself from the
// Atom's circuit diagram), its legends and the layout of the keys.

#include "cores/atom/keyboard.h"

#include <array>
#include <string>

namespace vitrine::cores::atom {

namespace {

constexpr int kCol(int c, int r) { return (c << 3) | r; }

constexpr Key kKeys[] = {
    {"Key ESC", kCol(0, 5)},
    {"Key 1", kCol(2, 1)},
    {"Key 2", kCol(1, 1)},
    {"Key 3", kCol(0, 1)},
    {"Key 4", kCol(9, 2)},
    {"Key 5", kCol(8, 2)},
    {"Key 6", kCol(7, 2)},
    {"Key 7", kCol(6, 2)},
    {"Key 8", kCol(5, 2)},
    {"Key 9", kCol(4, 2)},
    {"Key 0", kCol(3, 1)},
    {"Key Minus", kCol(0, 2)},
    {"Key Comma", kCol(1, 2)},
    {"Key SemiColon", kCol(2, 2)},
    {"Key Colon", kCol(3, 2)},
    {"Key RightBracket", kCol(6, 0)},
    {"Key Backslash", kCol(7, 0)},
    {"Key At", kCol(7, 3)},
    {"Key LeftBracket", kCol(8, 0)},
    {"Key Slash", kCol(8, 3)},
    {"Key Period", kCol(9, 3)},
    {"Key Caret", kCol(5, 0)},
    {"Key CursorUpDown", kCol(2, 0)},
    {"Key CursorLeftRight", kCol(3, 0)},
    {"Key Q", kCol(0, 4)},
    {"Key W", kCol(4, 5)},
    {"Key E", kCol(2, 3)},
    {"Key R", kCol(9, 5)},
    {"Key T", kCol(7, 5)},
    {"Key Y", kCol(2, 5)},
    {"Key U", kCol(6, 5)},
    {"Key I", kCol(8, 4)},
    {"Key O", kCol(2, 4)},
    {"Key P", kCol(1, 4)},
    {"Key A", kCol(6, 3)},
    {"Key S", kCol(8, 5)},
    {"Key D", kCol(3, 3)},
    {"Key F", kCol(1, 3)},
    {"Key G", kCol(0, 3)},
    {"Key H", kCol(9, 4)},
    {"Key J", kCol(7, 4)},
    {"Key K", kCol(6, 4)},
    {"Key L", kCol(5, 4)},
    {"Key Z", kCol(1, 5)},
    {"Key X", kCol(3, 5)},
    {"Key C", kCol(4, 3)},
    {"Key V", kCol(5, 5)},
    {"Key B", kCol(5, 3)},
    {"Key N", kCol(3, 4)},
    {"Key M", kCol(4, 4)},
    {"Key SPACE", kCol(9, 0)},
    {"Key RETURN", kCol(6, 1)},
    {"Key COPY", kCol(5, 1)},
    {"Key DELETE", kCol(4, 1)},
    {"Key LOCK", kCol(4, 0)},
    {"Key CTRL", kKeyCtrl},
    {"Key SHIFT", kKeyShift},
    {"Key REPT", kKeyRept},
    {"Key BREAK", kKeyBreak},
};

using emu::KeyCap;
using emu::KeyLegend;
using emu::KeyboardRow;
using Place = KeyLegend::Place;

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

// a key with a word on it (ESC, LOCK, RETURN): the same plastic, the word small
KeyCap word(std::string control, std::string text, float width = 1.0f, bool sticky = false) {
  auto k = key(std::move(control), std::move(text), {}, width);
  k.modifier = true;
  k.sticky = sticky;
  return k;
}

} // namespace

std::span<const Key> keys() { return kKeys; }

std::vector<KeyboardRow> keyboard_rows() {
  // the arrows are the ones moulded on the Atom's two cursor keys; the caret key has its own up arrow
  const std::string updown = "\xE2\x86\x95";     // ↕
  const std::string leftright = "\xE2\x86\x94";  // ↔
  const std::string up = "\xE2\x86\x91";         // ↑
  return {
      {{word("ESC", "ESC"), key("1", "1", "!"), key("2", "2", "\""), key("3", "3", "#"),
        key("4", "4", "$"), key("5", "5", "%"), key("6", "6", "&"), key("7", "7", "'"),
        key("8", "8", "("), key("9", "9", ")"), key("0", "0"), key("Minus", "-", "="),
        key("Caret", up), word("COPY", "COPY"), word("REPT", "REPT", 1.0f, true)},
       0.0f},
      {{key("Q", "Q"), key("W", "W"), key("E", "E"), key("R", "R"), key("T", "T"), key("Y", "Y"),
        key("U", "U"), key("I", "I"), key("O", "O"), key("P", "P"), key("Colon", ":", "*"),
        key("SemiColon", ";", "+"), key("RightBracket", "]"), key("LeftBracket", "["),
        key("CursorUpDown", updown)},
       0.0f},
      {{word("LOCK", "LOCK"), key("A", "A"), key("S", "S"), key("D", "D"), key("F", "F"), key("G", "G"),
        key("H", "H"), key("J", "J"), key("K", "K"), key("L", "L"), key("Backslash", "\\"),
        key("At", "@"), key("CursorLeftRight", leftright), word("RETURN", "RETURN", 2.0f)},
       0.0f},
      {{word("SHIFT", "SHIFT", 1.5f, true), key("Z", "Z"), key("X", "X"), key("C", "C"), key("V", "V"),
        key("B", "B"), key("N", "N"), key("M", "M"), key("Comma", ",", "<"), key("Period", ".", ">"),
        key("Slash", "/", "?"), word("DELETE", "DELETE"), word("CTRL", "CTRL", 1.0f, true),
        word("BREAK", "BREAK")},
       0.0f},
      {{key("SPACE", "", {}, 10.0f)}, 2.5f},
  };
}

} // namespace vitrine::cores::atom
