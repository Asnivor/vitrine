// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders: Nathan Woods, Nigel Barnes
// Derived from: MAME @ db241df3f0 src/mame/mattel/aquarius.cpp (the INPUT_PORTS keyboard matrix and key legends)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/aquarius/keyboard.h"

#include <string>
#include <utility>

namespace vitrine::cores::aquarius {

namespace {

using emu::KeyboardRow;
using emu::KeyCap;
using emu::KeyLegend;
using Place = KeyLegend::Place;

KeyLegend text(Place place, std::string s, std::uint32_t color = 0) { return {place, std::move(s), color, 0, false}; }

// A key with its name, the legend printed on it, the shifted legend at its top right, and the CTL keyword the
// overlay prints above it.
KeyCap key(std::string control, const char* main, const char* shifted = nullptr, const char* keyword = nullptr,
           float width = 1.0f, bool sticky = false, bool modifier = false) {
  std::vector<KeyLegend> legends;
  if (keyword != nullptr) {
    legends.push_back(text(Place::Above, keyword));
  }
  legends.push_back(text(Place::Main, main));
  if (shifted != nullptr) {
    legends.push_back(text(Place::TopRight, shifted));
  }
  KeyCap k{std::move(control), main, shifted != nullptr ? shifted : "", width, sticky, std::move(legends)};
  k.modifier = modifier;
  return k;
}

} // namespace

// The four rows of the real keyboard. Their right-hand punctuation and RTN are where the photographs show them:
// - _ = + ← \ end the number row, ; @ ends QWERTY, / ^ ends ASDF, and , < . > : * and RETURN end ZXCV.
std::vector<KeyboardRow> keyboard_rows() {
  KeyboardRow numbers;
  numbers.keys.push_back(key("RST", "RST", nullptr, nullptr, 1.0f));
  numbers.keys.push_back(key("Key 1", "1", "!", "RUN"));
  numbers.keys.push_back(key("Key 2", "2", "\"", "LIST"));
  numbers.keys.push_back(key("Key 3", "3", "#", "IF"));
  numbers.keys.push_back(key("Key 4", "4", "$", "THEN"));
  numbers.keys.push_back(key("Key 5", "5", "%", "GOTO"));
  numbers.keys.push_back(key("Key 6", "6", "&", "ON"));
  numbers.keys.push_back(key("Key 7", "7", "'", "GOSUB"));
  numbers.keys.push_back(key("Key 8", "8", "(", "RETURN"));
  numbers.keys.push_back(key("Key 9", "9", ")", "COPY"));
  numbers.keys.push_back(key("Key 0", "0", "?"));
  numbers.keys.push_back(key("Key Minus", "-", "_", "FOR"));
  numbers.keys.push_back(key("Key Equals", "=", "+", "NEXT"));
  numbers.keys.push_back(key("Key Backspace", "\xE2\x86\x90", "\\"));

  KeyboardRow qwerty;
  qwerty.keys.push_back(key("Key Ctrl", "CTL", nullptr, nullptr, 1.0f, false, true));
  qwerty.keys.push_back(key("Key Q", "Q"));
  qwerty.keys.push_back(key("Key W", "W", nullptr, "REM"));
  qwerty.keys.push_back(key("Key E", "E", nullptr, "DIM"));
  qwerty.keys.push_back(key("Key R", "R", nullptr, "RETYP"));
  qwerty.keys.push_back(key("Key T", "T", nullptr, "INPUT"));
  qwerty.keys.push_back(key("Key Y", "Y"));
  qwerty.keys.push_back(key("Key U", "U"));
  qwerty.keys.push_back(key("Key I", "I"));
  qwerty.keys.push_back(key("Key O", "O"));
  qwerty.keys.push_back(key("Key P", "P"));
  qwerty.keys.push_back(key("Key Semicolon", ";", "@", "POKE"));

  KeyboardRow asdf;
  asdf.keys.push_back(key("Key Shift", "SHIFT", nullptr, nullptr, 1.5f, true, true));
  asdf.keys.push_back(key("Key A", "A", nullptr, "CSAVE"));
  asdf.keys.push_back(key("Key S", "S", nullptr, "STPLST"));
  asdf.keys.push_back(key("Key D", "D", nullptr, "READ"));
  asdf.keys.push_back(key("Key F", "F", nullptr, "DATA"));
  asdf.keys.push_back(key("Key G", "G", nullptr, "BELL"));
  asdf.keys.push_back(key("Key H", "H"));
  asdf.keys.push_back(key("Key J", "J", nullptr, "PSET"));
  asdf.keys.push_back(key("Key K", "K", nullptr, "PRESET"));
  asdf.keys.push_back(key("Key L", "L", nullptr, "POINT"));
  asdf.keys.push_back(key("Key Slash", "/", "^"));

  KeyboardRow zxcv;
  zxcv.keys.push_back(key("Key Space", "SPACE", nullptr, "CHR$", 1.5f));
  zxcv.keys.push_back(key("Key Z", "Z", nullptr, "CLOAD"));
  zxcv.keys.push_back(key("Key X", "X", nullptr, "DELINE"));
  zxcv.keys.push_back(key("Key C", "C", nullptr, "STOP"));
  zxcv.keys.push_back(key("Key V", "V", nullptr, "LEFT$"));
  zxcv.keys.push_back(key("Key B", "B", nullptr, "MID$"));
  zxcv.keys.push_back(key("Key N", "N", nullptr, "RIGHT$"));
  zxcv.keys.push_back(key("Key M", "M"));
  zxcv.keys.push_back(key("Key Comma", ",", "<", "STR$"));
  zxcv.keys.push_back(key("Key Period", ".", ">", "VAL"));
  zxcv.keys.push_back(key("Key Colon", ":", "*", "PEEK"));
  zxcv.keys.push_back(key("Key Return", "RTN", nullptr, "RETURN", 1.8f));
  return {numbers, qwerty, asdf, zxcv};
}

} // namespace vitrine::cores::aquarius
