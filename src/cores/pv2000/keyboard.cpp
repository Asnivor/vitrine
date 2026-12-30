// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Wilbert Pol
// Derived from: MAME @ db241df3f0 src/mame/casio/pv2000.cpp (the keyboard legends and input ports)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/pv2000/keyboard.h"

#include <string>

namespace vitrine::cores::pv2000 {

namespace {

using emu::KeyCap;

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

KeyCap modifier(const char* control, const char* label, float width) {
  KeyCap k = key(control, label, "", width);
  k.modifier = true;
  return k;
}

KeyCap sticky(const char* control, const char* label, float width) {
  KeyCap k = key(control, label, "", width);
  k.sticky = true;
  k.modifier = true;
  return k;
}

} // namespace

std::vector<emu::KeyboardRow> keyboard_rows() {
  std::vector<emu::KeyboardRow> rows(6);

  // The function/control strip along the top (the machine's Stop, Mode and Del sit there; the machine is
  // Japanese and its keys keep their Latin legends).
  rows[0].keys = {modifier("Key Color", "COLOR", 1.5f), modifier("Key Func", "FUNC", 1.5f),
                  key("Key Hiragana", "KANA"), key("Key Stop", "STOP", "", 1.25f),
                  gap(0.5f), key("Key Mode", "MODE"), key("Key Del", "DEL"),
                  gap(0.5f), key("Key Home", "HOME", "", 1.25f)};

  // The number row: standard JIS order, with the Yen key after ^.
  rows[1].keys = {key("Key 1", "1", "!"), key("Key 2", "2", "\""), key("Key 3", "3", "#"),
                  key("Key 4", "4", "$"), key("Key 5", "5", "%"), key("Key 6", "6", "&"),
                  key("Key 7", "7", "'"), key("Key 8", "8", "("), key("Key 9", "9", ")"),
                  key("Key 0", "0"), key("Key Minus", "-", "="), key("Key Caret", "^", "~"),
                  key("Key Yen", "\xC2\xA5", "|")};

  rows[2].keys = {key("Key Q", "Q"), key("Key W", "W"), key("Key E", "E"), key("Key R", "R"),
                  key("Key T", "T"), key("Key Y", "Y"), key("Key U", "U"), key("Key I", "I"),
                  key("Key O", "O"), key("Key P", "P"), key("Key At", "@", "`"),
                  key("Key Left Bracket", "[", "{"), gap(0.5f), key("Key Return", "RETURN", "", 1.75f)};

  rows[3].keys = {key("Key A", "A"), key("Key S", "S"), key("Key D", "D"), key("Key F", "F"),
                  key("Key G", "G"), key("Key H", "H"), key("Key J", "J"), key("Key K", "K"),
                  key("Key L", "L"), key("Key Semicolon", ";", "+"), key("Key Colon", ":", "*"),
                  key("Key Right Bracket", "]", "}"), sticky("Key Shift", "SHIFT", 1.5f)};

  rows[4].keys = {sticky("Key Shift", "SHIFT", 1.75f), key("Key Z", "Z"), key("Key X", "X"),
                  key("Key C", "C"), key("Key V", "V"), key("Key B", "B"), key("Key N", "N"),
                  key("Key M", "M"), key("Key Comma", ",", "<"), key("Key Period", ".", ">"),
                  key("Key Slash", "/", "?"), gap(1.0f), key("Key CRSR Up", "\xE2\x86\x91"),
                  key("Key CRSR Down", "\xE2\x86\x93")};

  // The bottom row and the cursor cluster (the eight directions: four arrows and four diagonals).
  rows[5].keys = {key("Key Space", "SPACE", "", 6.0f), key("Key CRSR Left", "\xE2\x86\x90"),
                  key("Key CRSR Right", "\xE2\x86\x92"), gap(0.5f),
                  key("Key CRSR Up+Left", "\xE2\x86\x96"), key("Key CRSR Up+Right", "\xE2\x86\x97"),
                  key("Key CRSR Down+Left", "\xE2\x86\x99"), key("Key CRSR Down+Right", "\xE2\x86\x98")};
  return rows;
}

} // namespace vitrine::cores::pv2000
