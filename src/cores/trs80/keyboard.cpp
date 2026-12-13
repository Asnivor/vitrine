// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Juergen Buchmueller, Robbbert
// Derived from: MAME src/mame/trs/trs80.cpp and trs80m3.cpp (the keyboard matrix's rows and bits)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
// The TRS-80's keyboard: a scanned matrix, not an ASCII encoder. The ROM writes an address in
// &3800-&38FF whose bits 0-7 each select a row, and reads the columns' lines: a pressed key grounds
// its column's line, so the bit reads 1 (the board's pull-ups). The rows and bits are the
// schematic's (the Model I handbook's keyboard schematic; MAME's trs80 driver has the same matrix).

#include "cores/trs80/keyboard.h"

#include <array>
#include <string>

namespace vitrine::cores::trs80 {

namespace {

using emu::KeyCap;
using emu::KeyLegend;
using emu::KeyboardRow;
using Place = KeyLegend::Place;

// The Model I's 53 keys: the letters alphabetically (three rows of nine), the digits, the punctuation,
// the control keys, and the two shifts.
constexpr Key kKeys[] = {
    {"Key @", 0, 0},
    {"Key A", 0, 1}, {"Key B", 0, 2}, {"Key C", 0, 3}, {"Key D", 0, 4}, {"Key E", 0, 5}, {"Key F", 0, 6},
    {"Key G", 0, 7},
    {"Key H", 1, 0}, {"Key I", 1, 1}, {"Key J", 1, 2}, {"Key K", 1, 3}, {"Key L", 1, 4}, {"Key M", 1, 5},
    {"Key N", 1, 6}, {"Key O", 1, 7},
    {"Key P", 2, 0}, {"Key Q", 2, 1}, {"Key R", 2, 2}, {"Key S", 2, 3}, {"Key T", 2, 4}, {"Key U", 2, 5},
    {"Key V", 2, 6}, {"Key W", 2, 7},
    {"Key X", 3, 0}, {"Key Y", 3, 1}, {"Key Z", 3, 2},
    {"Key Up", 6, 3, 3, 3}, {"Key Down", 6, 4, 3, 4}, {"Key Left", 6, 5, 3, 5}, {"Key Right", 6, 6, 3, 6},
    {"Key Underscore", 3, 7},
    {"Key 0", 4, 0}, {"Key 1", 4, 1}, {"Key 2", 4, 2}, {"Key 3", 4, 3}, {"Key 4", 4, 4}, {"Key 5", 4, 5},
    {"Key 6", 4, 6}, {"Key 7", 4, 7},
    {"Key 8", 5, 0}, {"Key 9", 5, 1}, {"Key Colon", 5, 2}, {"Key Semicolon", 5, 3}, {"Key Comma", 5, 4},
    {"Key Minus", 5, 5}, {"Key Period", 5, 6}, {"Key Slash", 5, 7},
    {"Key Enter", 6, 0}, {"Key Clear", 6, 1}, {"Key Break", 6, 2}, {"Key Space", 6, 7},
    {"Key Shift", 7, 0},
};

KeyCap key(std::string control, std::string main, std::string above = {}, float width = 1.0f) {
  KeyCap k;
  k.control = "Key " + std::move(control);
  k.label = std::move(main);
  k.width = width;
  k.legends.push_back({Place::Main, k.label});
  if (!above.empty()) {
    k.legends.push_back({Place::Top, std::move(above)});
  }
  return k;
}

KeyCap word(std::string control, std::string text, float width = 1.0f) {
  KeyCap k = key(std::move(control), std::move(text), {}, width);
  k.legends.clear();
  k.legends.push_back({Place::Main, k.label});
  k.modifier = true;
  return k;
}

} // namespace

std::span<const Key> keys() { return kKeys; }

std::vector<KeyboardRow> keyboard_rows(bool model_iii) {
  const std::string up = "\xE2\x86\x91";    // ↑
  const std::string down = "\xE2\x86\x93";  // ↓
  const std::string left = "\xE2\x86\x90";  // ←
  const std::string right = "\xE2\x86\x92"; // →
  auto arrow = [](std::string control, std::string glyph) {
    KeyCap k;
    k.control = "Key " + control;
    k.label = glyph;
    k.legends.push_back({Place::Main, glyph});
    return k;
  };
  std::vector<KeyboardRow> rows;
  rows.push_back({{key("@", "@"), key("A", "A"), key("B", "B"), key("C", "C"), key("D", "D"), key("E", "E"),
                   key("F", "F"), key("G", "G"), key("H", "H")},
                  0.0f});
  rows.push_back({{key("I", "I"), key("J", "J"), key("K", "K"), key("L", "L"), key("M", "M"), key("N", "N"),
                   key("O", "O"), key("P", "P"), key("Q", "Q")},
                  0.0f});
  rows.push_back({{key("R", "R"), key("S", "S"), key("T", "T"), key("U", "U"), key("V", "V"), key("W", "W"),
                   key("X", "X"), key("Y", "Y"), key("Z", "Z")},
                  0.0f});
  rows.push_back({{key("0", "0"), key("1", "1"), key("2", "2"), key("3", "3"), key("4", "4"), key("5", "5"),
                   key("6", "6"), key("7", "7"), key("8", "8"), key("9", "9")},
                  0.0f});
  rows.push_back({{key("Colon", ":", "*"), key("Semicolon", ";", "+"), key("Comma", ",", "<"),
                   key("Minus", "-", "="), key("Period", ".", ">"), key("Slash", "/", "?")},
                  0.0f});
  rows.push_back({{word("Enter", "ENTER", 1.6f), word("Clear", "CLEAR", 1.6f), word("Break", "BREAK", 1.3f),
                   arrow("Up", up), arrow("Down", down), arrow("Left", left), arrow("Right", right),
                   word("Space", "SPACE", 5.0f)},
                  0.0f});
  rows.push_back({{word("Shift", "SHIFT", 2.0f), word("Shift", "SHIFT", 2.0f)}, 0.0f});
  if (model_iii) {
    // the Model III's 12-key numeric keypad, wired in parallel with the main keyboard's keys
    rows.push_back({{key("7", "7", {}, 0.8f), key("8", "8", {}, 0.8f), key("9", "9", {}, 0.8f),
                     key("4", "4", {}, 0.8f), key("5", "5", {}, 0.8f), key("6", "6", {}, 0.8f),
                     key("1", "1", {}, 0.8f), key("2", "2", {}, 0.8f), key("3", "3", {}, 0.8f),
                     key("0", "0", {}, 0.8f), key("Period", ".", {}, 0.8f), word("Enter", "ENTER", 0.8f)},
                    0.0f});
  }
  return rows;
}

} // namespace vitrine::cores::trs80