// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/zx80/keyboard.h"

#include <string>
#include <utility>

namespace vitrine::cores::zx80 {

namespace {

using emu::KeyCap;
using emu::KeyLegend;
using emu::KeyboardRow;
using Place = KeyLegend::Place;

constexpr std::uint32_t kRed = 0xFF6A5A;  // the shifted symbol, printed in red on the ZX80's case

KeyLegend text(Place place, std::string s, std::uint32_t color = 0) { return {place, std::move(s), color, 0, false}; }

KeyCap key(std::string control, std::vector<KeyLegend> legends, float width = 1.0f, bool sticky = false) {
  KeyCap k{"Key " + control, {}, {}, width, sticky, std::move(legends)};
  for (const auto& l : k.legends) {
    if (l.place == Place::Main) {
      k.label = l.text;
    }
  }
  return k;
}

// A key with its character, the keyword printed above it and the shifted symbol beside it.
KeyCap key(const char* main, const char* keyword, const char* shifted, float width = 1.0f) {
  std::vector<KeyLegend> l;
  if (keyword != nullptr) {
    l.push_back(text(Place::Above, keyword));
  }
  l.push_back(text(Place::Main, main));
  if (shifted != nullptr) {
    l.push_back(text(Place::TopRight, shifted, kRed));
  }
  return key(std::string(main), std::move(l), width);
}

} // namespace

// The ZX80's keyboard, key for key with the legends printed on its case (the keyword a letter key enters in K
// mode above it, and the shifted symbol beside it).
std::vector<KeyboardRow> keyboard_rows() {
  KeyboardRow digits;
  static const char* const kShifted[10] = {"!", "@", "#", "$", "%", "&", "'", "(", ")", "_"};
  for (int i = 0; i < 10; ++i) {
    const std::string d = std::string(1, static_cast<char>('1' + i));
    std::vector<KeyLegend> l = {text(Place::Main, d), text(Place::TopRight, kShifted[i], kRed)};
    digits.keys.push_back(key(d, std::move(l)));
  }

  KeyboardRow q;
  q.keys.push_back(key("Q", "PLOT", "<="));
  q.keys.push_back(key("W", "DRAW", "<>"));
  q.keys.push_back(key("E", "REM", ">="));
  q.keys.push_back(key("R", "RUN", "<"));
  q.keys.push_back(key("T", "RAND", ">"));
  q.keys.push_back(key("Y", "RETURN", "AND"));
  q.keys.push_back(key("U", "IF", "OR"));
  q.keys.push_back(key("I", "INPUT", "AT"));
  q.keys.push_back(key("O", "POKE", ";"));
  q.keys.push_back(key("P", "PRINT", "\""));

  KeyboardRow a{{}, 0.5f};
  a.keys.push_back(key("A", "NEW", "STOP"));
  a.keys.push_back(key("S", "SAVE", "NOT"));
  a.keys.push_back(key("D", "DIM", "STEP"));
  a.keys.push_back(key("F", "FOR", "TO"));
  a.keys.push_back(key("G", "GOTO", "THEN"));
  a.keys.push_back(key("H", "GOSUB", "UP"));
  a.keys.push_back(key("J", "LOAD", "-"));
  a.keys.push_back(key("K", "LIST", "+"));
  a.keys.push_back(key("L", "LET", "="));
  a.keys.push_back(key("NewLine", {text(Place::Main, "NEWLINE")}, 1.3f));

  KeyboardRow z;
  z.keys.push_back(key("Shift", {text(Place::Main, "SHIFT")}, 1.3f, true));
  z.keys.push_back(key("Z", "COPY", ":"));
  z.keys.push_back(key("X", "CLEAR", "\xC2\xA3"));
  z.keys.push_back(key("C", "CONT", "?"));
  z.keys.push_back(key("V", "CLS", "/"));
  z.keys.push_back(key("B", "BORDER", "*"));
  z.keys.push_back(key("N", "NEXT", ","));
  z.keys.push_back(key("M", "PAUSE", "."));
  z.keys.push_back(key("Period", {text(Place::Main, ".")}, 1.0f));
  z.keys.push_back(key("Space", {text(Place::Top, "BREAK"), text(Place::Main, "SPACE")}, 2.0f));
  return {digits, q, a, z};
}

} // namespace vitrine::cores::zx80
