// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The C16's, C116's and Plus/4's keyboards as their cases lay them out (VICE's keymaps' drawings of the three, and
// photographs): the same matrix under three arrangements. The C16 has the four cursor keys in its top row and the
// function keys in a column at the right; the Plus/4 has its function keys in a row above, and the cursor keys in a
// diamond at the bottom right; the C116 has rubber keys and the function keys above.

#include "cores/c16/keyboard.h"

#include <string>
#include <utility>

namespace vitrine::cores::c16 {

namespace {

using emu::KeyCap;
using emu::KeyboardRow;
using emu::KeyLegend;
using Place = KeyLegend::Place;

KeyCap key(std::string control, std::string main, std::string above = {}, std::string colour = {},
           float width = 1.0f) {
  KeyCap k;
  k.control = "Key " + std::move(control);
  k.label = main;
  k.width = width;
  if (!above.empty()) {
    k.legends.push_back({Place::Top, std::move(above)});
  }
  k.legends.push_back({Place::Main, std::move(main)});
  if (!colour.empty()) {
    k.legends.push_back({Place::TopRight, std::move(colour)});
  }
  return k;
}

KeyCap word(std::string control, std::string text, float width, bool sticky = false) {
  auto k = key(std::move(control), std::move(text), {}, {}, width);
  k.modifier = true;
  k.sticky = sticky;
  return k;
}

KeyCap fkey(const char* control, const char* main, const char* shifted, float width = 1.0f) {
  auto k = key(control, main, shifted, {}, width);
  k.accent = true;
  return k;
}

KeyCap gap(float width) {
  KeyCap k;
  k.width = width;
  return k;
}

// The digits with their shifted symbols and the colour names above them.
std::vector<KeyCap> digits() {
  return {key("1", "1", "!", "BLK"), key("2", "2", "\"", "WHT"), key("3", "3", "#", "RED"), key("4", "4", "$", "CYN"),
          key("5", "5", "%", "PUR"), key("6", "6", "&", "GRN"),  key("7", "7", "'", "BLU"), key("8", "8", "(", "YEL"),
          key("9", "9", ")", "RVS ON"), key("0", "0", "^", "RVS OFF")};
}

std::vector<KeyCap> qwerty() {
  return {key("Q", "Q"), key("W", "W"), key("E", "E"), key("R", "R"), key("T", "T"),
          key("Y", "Y"), key("U", "U"), key("I", "I"), key("O", "O"), key("P", "P")};
}

std::vector<KeyCap> asdf() {
  return {key("A", "A"), key("S", "S"), key("D", "D"), key("F", "F"), key("G", "G"),
          key("H", "H"), key("J", "J"), key("K", "K"), key("L", "L"), key("Colon", ":", "["), key("Semicolon", ";", "]")};
}

std::vector<KeyCap> zxcv() {
  return {key("Z", "Z"), key("X", "X"), key("C", "C"), key("V", "V"), key("B", "B"), key("N", "N"),
          key("M", "M"), key("Comma", ",", "<"), key("Period", ".", ">"), key("Slash", "/", "?")};
}

void append(std::vector<KeyCap>& row, std::vector<KeyCap> more) {
  for (auto& k : more) {
    row.push_back(std::move(k));
  }
}

// \xC2\xA3 pound, \xCF\x80 pi, \xE2\x86\x91 \xE2\x86\x93 \xE2\x86\x90 \xE2\x86\x92 the arrows

std::vector<KeyboardRow> c16_rows() {
  std::vector<KeyboardRow> rows(5);
  rows[0].keys.push_back(word("Escape", "ESC", 1.0f));
  append(rows[0].keys, digits());
  append(rows[0].keys, {key("Cursor Left", "\xE2\x86\x90"), key("Cursor Right", "\xE2\x86\x92"),
                        key("Cursor Up", "\xE2\x86\x91"), key("Cursor Down", "\xE2\x86\x93"),
                        word("Insert/Delete", "INST DEL", 1.0f), gap(0.5f), fkey("F1", "f1", "f4")});
  rows[1].keys.push_back(word("Control", "CTRL", 1.5f, true));
  append(rows[1].keys, qwerty());
  append(rows[1].keys, {key("At", "@"), key("Plus", "+"), key("Minus", "-"), word("Clear/Home", "CLEAR HOME", 1.5f),
                        gap(0.5f), fkey("F2", "f2", "f5")});
  rows[2].keys.push_back(word("Run/Stop", "RUN STOP", 1.0f));
  rows[2].keys.push_back(word("Shift Lock", "SHIFT LOCK", 1.0f));
  append(rows[2].keys, asdf());
  append(rows[2].keys, {key("Asterisk", "*"), word("Return", "RETURN", 2.0f), gap(0.5f), fkey("F3", "f3", "f6")});
  rows[3].keys.push_back(word("Commodore", "C=", 1.0f, true));
  rows[3].keys.push_back(word("Left Shift", "SHIFT", 1.5f, true));
  append(rows[3].keys, zxcv());
  append(rows[3].keys, {word("Right Shift", "SHIFT", 1.5f, true), key("Pound", "\xC2\xA3"), key("Equal", "=", "\xCF\x80"),
                        gap(0.5f), fkey("Help", "HELP", "f7")});
  rows[4].keys.push_back(key("Space", "", {}, {}, 9.0f));
  rows[4].indent = 3.0f;
  return rows;
}

std::vector<KeyboardRow> plus4_rows() {
  std::vector<KeyboardRow> rows(7);
  rows[0].keys = {fkey("F1", "F1", "F4", 1.5f), fkey("F2", "F2", "F5", 1.5f), fkey("F3", "F3", "F6", 1.5f),
                  fkey("Help", "HELP", "F7", 1.5f)};
  rows[0].indent = 1.0f;
  rows[1].keys.push_back(word("Escape", "ESC", 1.0f));
  append(rows[1].keys, digits());
  append(rows[1].keys, {key("Plus", "+"), key("Minus", "-"), key("Equal", "=", "\xCF\x80"),
                        word("Clear/Home", "CLEAR HOME", 1.0f), word("Insert/Delete", "INST DEL", 1.0f)});
  rows[2].keys.push_back(word("Control", "CTRL", 1.5f, true));
  append(rows[2].keys, qwerty());
  append(rows[2].keys, {key("At", "@"), key("Pound", "\xC2\xA3"), key("Asterisk", "*"), word("Control", "CTRL", 1.5f, true)});
  rows[3].keys.push_back(word("Run/Stop", "RUN STOP", 1.0f));
  rows[3].keys.push_back(word("Shift Lock", "SHIFT LOCK", 1.0f));
  append(rows[3].keys, asdf());
  rows[3].keys.push_back(word("Return", "RETURN", 2.0f));
  rows[4].keys.push_back(word("Commodore", "C=", 1.0f, true));
  rows[4].keys.push_back(word("Left Shift", "SHIFT", 1.5f, true));
  append(rows[4].keys, zxcv());
  append(rows[4].keys, {word("Right Shift", "SHIFT", 1.5f, true), gap(1.0f), key("Cursor Up", "\xE2\x86\x91")});
  rows[5].keys = {key("Space", "", {}, {}, 9.0f), gap(2.5f), key("Cursor Left", "\xE2\x86\x90"), gap(1.0f),
                  key("Cursor Right", "\xE2\x86\x92")};
  rows[5].indent = 3.0f;
  rows[6].keys = {key("Cursor Down", "\xE2\x86\x93")};
  rows[6].indent = 15.5f;
  return rows;
}

std::vector<KeyboardRow> c116_rows() {
  std::vector<KeyboardRow> rows(6);
  rows[0].keys = {fkey("F1", "F1", "F4"), fkey("F2", "F2", "F5"), fkey("F3", "F3", "F6"), fkey("Help", "HELP", "F7"),
                  gap(7.0f), word("Clear/Home", "CLEAR HOME", 1.0f), word("Insert/Delete", "INST DEL", 1.0f)};
  rows[1].keys.push_back(word("Escape", "ESC", 1.0f));
  append(rows[1].keys, digits());
  append(rows[1].keys, {key("Plus", "+"), key("Minus", "-"), key("Asterisk", "*")});
  rows[2].keys.push_back(word("Control", "CTRL", 1.5f, true));
  append(rows[2].keys, qwerty());
  append(rows[2].keys, {key("At", "@"), word("Return", "RETURN", 1.5f)});
  rows[3].keys.push_back(word("Run/Stop", "RUN STOP", 1.0f));
  rows[3].keys.push_back(key("Pound", "\xC2\xA3"));
  append(rows[3].keys, asdf());
  append(rows[3].keys, {key("Equal", "=", "\xCF\x80"), gap(0.5f), key("Cursor Up", "\xE2\x86\x91")});
  rows[4].keys.push_back(word("Commodore", "C=", 1.0f, true));
  rows[4].keys.push_back(word("Left Shift", "SHIFT", 1.5f, true));
  append(rows[4].keys, zxcv());
  append(rows[4].keys, {word("Right Shift", "SHIFT", 1.5f, true), key("Cursor Left", "\xE2\x86\x90"),
                        key("Cursor Right", "\xE2\x86\x92")});
  // (the C116 has no SHIFT LOCK: its place is the pound key's)
  rows[5].keys = {gap(3.0f), key("Space", "", {}, {}, 10.0f), gap(3.5f), key("Cursor Down", "\xE2\x86\x93")};
  return rows;
}

} // namespace

std::vector<KeyboardRow> keyboard_rows(Layout layout) {
  switch (layout) {
    case Layout::Plus4: return plus4_rows();
    case Layout::C116: return c116_rows();
    default: return c16_rows();
  }
}

} // namespace vitrine::cores::c16
