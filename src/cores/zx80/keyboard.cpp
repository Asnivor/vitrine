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
  // The legends are the 4K ROM's own (its key table at &006C, the shifted codes after it, and the keyword table:
  // a letter key's keyword in K mode is the keyword table's entry for that letter, A LIST to Y REM). The ZX81's
  // differ: PRINT is on O here, not P. The shifted graphics on Q-T and A-G are left unprinted.
  KeyboardRow digits;
  static const char* const kShifted[10] = {"NOT", "AND",           "THEN",          "TO",
                                           "\xE2\x86\x90", "\xE2\x86\x93", "\xE2\x86\x91", "\xE2\x86\x92",
                                           "HOME", "RUBOUT"};
  for (int i = 0; i < 10; ++i) {
    const std::string d = std::string(1, static_cast<char>(i == 9 ? '0' : '1' + i));
    std::vector<KeyLegend> l = {text(Place::Main, d), text(Place::TopRight, kShifted[i], kRed)};
    digits.keys.push_back(key(d, std::move(l)));
  }

  KeyboardRow q;
  q.keys.push_back(key("Q", "NEW", nullptr));
  q.keys.push_back(key("W", "LOAD", nullptr));
  q.keys.push_back(key("E", "SAVE", nullptr));
  q.keys.push_back(key("R", "RUN", nullptr));
  q.keys.push_back(key("T", "CONTINUE", nullptr));
  q.keys.push_back(key("Y", "REM", "\""));
  q.keys.push_back(key("U", "IF", "$"));
  q.keys.push_back(key("I", "INPUT", "("));
  q.keys.push_back(key("O", "PRINT", ")"));
  q.keys.push_back(key("P", nullptr, "*"));

  KeyboardRow a{{}, 0.5f};
  a.keys.push_back(key("A", "LIST", nullptr));
  a.keys.push_back(key("S", "STOP", nullptr));
  a.keys.push_back(key("D", "DIM", nullptr));
  a.keys.push_back(key("F", "FOR", nullptr));
  a.keys.push_back(key("G", "GO TO", nullptr));
  a.keys.push_back(key("H", "POKE", "**"));
  a.keys.push_back(key("J", "RANDOMISE", "-"));
  a.keys.push_back(key("K", "LET", "+"));
  a.keys.push_back(key("L", nullptr, "="));
  a.keys.push_back(key("NewLine", {text(Place::Main, "NEWLINE"), text(Place::TopRight, "EDIT", kRed)}, 1.3f));

  KeyboardRow z;
  z.keys.push_back(key("Shift", {text(Place::Main, "SHIFT")}, 1.3f, true));
  z.keys.push_back(key("Z", nullptr, ":"));
  z.keys.push_back(key("X", "CLEAR", ";"));
  z.keys.push_back(key("C", "CLS", "?"));
  z.keys.push_back(key("V", "GO SUB", "/"));
  z.keys.push_back(key("B", "RETURN", "OR"));
  z.keys.push_back(key("N", "NEXT", "<"));
  z.keys.push_back(key("M", nullptr, ">"));
  z.keys.push_back(key("Period", {text(Place::Main, "."), text(Place::TopRight, ",", kRed)}, 1.0f));
  z.keys.push_back(key("Space", {text(Place::Main, "SPACE"), text(Place::TopRight, "\xC2\xA3", kRed)}, 2.0f));
  return {digits, q, a, z};
}
} // namespace vitrine::cores::zx80
