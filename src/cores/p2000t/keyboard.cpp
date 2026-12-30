// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Paul Daniels
// Derived from: MAME @ db241df3f0 src/mame/philips/p2000t.cpp (the keyboard matrix rows, bits and key legends)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/p2000t/keyboard.h"

#include <string>

namespace vitrine::cores::p2000t {

namespace {

Key make(const char* control, int row, int bit, const char* main, const char* alt = "", float width = 1.0f,
         bool modifier = false) {
  Key key;
  key.control = control;
  key.row = row;
  key.bit = bit;
  key.main = main;
  key.alt = alt;
  key.width = width;
  key.modifier = modifier;
  return key;
}

struct RowEntry {
  const char* control;
  float width;
  float indent;
};

} // namespace

const std::vector<Key>& keys() {
  static const std::vector<Key> kKeys = {
      // Row 0 of the matrix
      make("Key Left", 0, 0, "\xE2\x86\x90"),
      make("Key 6", 0, 1, "6", "&"),
      make("Key Up", 0, 2, "\xE2\x86\x91"),
      make("Key Q", 0, 3, "Q"),
      make("Key 3", 0, 4, "3", "\xC2\xA3"),
      make("Key 5", 0, 5, "5", "%"),
      make("Key 7", 0, 6, "7", "'"),
      make("Key 4", 0, 7, "4", "$"),
      // Row 1
      make("Key Tab", 1, 0, "TAB", "", 1.5f),
      make("Key H", 1, 1, "H"),
      make("Key Z", 1, 2, "Z"),
      make("Key S", 1, 3, "S"),
      make("Key D", 1, 4, "D"),
      make("Key G", 1, 5, "G"),
      make("Key J", 1, 6, "J"),
      make("Key F", 1, 7, "F"),
      // Row 2
      make("Key Keypad Comma", 2, 0, ",", "ENT"),
      make("Key Space", 2, 1, "", "", 6.0f),
      make("Key Keypad 00", 2, 2, "00"),
      make("Key Keypad 0", 2, 3, "0"),
      make("Key Hash", 2, 4, "#", "\xE2\x96\xAA"),
      make("Key Down", 2, 5, "\xE2\x86\x93"),
      make("Key Comma", 2, 6, ","),
      make("Key Right", 2, 7, "\xE2\x86\x92"),
      // Row 3
      make("Key Shift Lock", 3, 0, "SHIFT LOCK", "", 1.5f, true),
      make("Key N", 3, 1, "N"),
      make("Key Less", 3, 2, "<", ">"),
      make("Key X", 3, 3, "X"),
      make("Key C", 3, 4, "C"),
      make("Key B", 3, 5, "B"),
      make("Key M", 3, 6, "M"),
      make("Key V", 3, 7, "V"),
      // Row 4
      make("Key Code", 4, 0, "CODE", "", 1.5f, true),
      make("Key Y", 4, 1, "Y"),
      make("Key A", 4, 2, "A"),
      make("Key W", 4, 3, "W"),
      make("Key E", 4, 4, "E"),
      make("Key T", 4, 5, "T"),
      make("Key U", 4, 6, "U"),
      make("Key R", 4, 7, "R"),
      // Row 5
      make("Key Clrln", 5, 0, "CLRLN", "", 1.5f),
      make("Key 9", 5, 1, "9", ")"),
      make("Key Keypad Plus", 5, 2, "+", "*"),
      make("Key Keypad Minus", 5, 3, "-", "/"),
      make("Key Delete", 5, 4, "DEL", "", 1.5f, true),
      make("Key 0", 5, 5, "0", "="),
      make("Key 1", 5, 6, "1", "!"),
      make("Key Minus", 5, 7, "-", "\xE2\x80\x94"),
      // Row 6
      make("Key Keypad 9", 6, 0, "9"),
      make("Key O", 6, 1, "O"),
      make("Key Keypad 8", 6, 2, "8"),
      make("Key Keypad 7", 6, 3, "7"),
      make("Key Return", 6, 4, "RETURN", "", 1.75f),
      make("Key P", 6, 5, "P"),
      make("Key 8", 6, 6, "8", "("),
      make("Key At", 6, 7, "@", "\xE2\x86\x91"),
      // Row 7
      make("Key Keypad 3", 7, 0, "3"),
      make("Key Period", 7, 1, "."),
      make("Key Keypad 2", 7, 2, "2"),
      make("Key Keypad 1", 7, 3, "1"),
      make("Key Arrows", 7, 4, "\xE2\x86\x92", "\xE2\x86\x90"),
      make("Key Slash", 7, 5, "/", "?"),
      make("Key K", 7, 6, "K"),
      make("Key 2", 7, 7, "2", "\""),
      // Row 8
      make("Key Keypad 6", 8, 0, "6"),
      make("Key L", 8, 1, "L"),
      make("Key Keypad 5", 8, 2, "5"),
      make("Key Keypad 4", 8, 3, "4"),
      make("Key Fraction", 8, 4, "\xC2\xBC", "\xC2\xBE"),
      make("Key Semicolon", 8, 5, ";", "+"),
      make("Key I", 8, 6, "I"),
      make("Key Colon", 8, 7, ":", "*"),
      // Row 9: the two shift keys share their row with the unused contacts
      make("Key Shift", 9, 0, "SHIFT", "", 1.75f, true),
      make("Key Right Shift", 9, 7, "SHIFT", "", 1.75f, true),
  };
  return kKeys;
}

std::vector<emu::KeyboardRow> keyboard_rows() {
  // The keyboard's physical rows, left to right, with the keypad at the right: the rows as on the
  // P2000T's keyboard. `nullptr` entries leave a gap of one standard key.
  static const RowEntry kRows[][20] = {
      {{"Key Code", 1.5f, 0}, {"Key Less", 1, 0}, {"Key 1", 1, 0}, {"Key 2", 1, 0}, {"Key 3", 1, 0},
       {"Key 4", 1, 0}, {"Key 5", 1, 0}, {"Key 6", 1, 0}, {"Key 7", 1, 0}, {"Key 8", 1, 0},
       {"Key 9", 1, 0}, {"Key 0", 1, 0}, {"Key Minus", 1, 0}, {"Key Fraction", 1, 0}, {"Key Delete", 1.5f, 0},
       {nullptr, 0, 1.0f}, {"Key Keypad 7", 1, 0}, {"Key Keypad 8", 1, 0}, {"Key Keypad 9", 1, 0},
       {"Key Keypad Plus", 1, 0}},
      {{"Key Tab", 1.5f, 0}, {"Key Q", 1, 0}, {"Key W", 1, 0}, {"Key E", 1, 0}, {"Key R", 1, 0},
       {"Key T", 1, 0}, {"Key Y", 1, 0}, {"Key U", 1, 0}, {"Key I", 1, 0}, {"Key O", 1, 0},
       {"Key P", 1, 0}, {"Key At", 1, 0}, {"Key Arrows", 1, 0}, {"Key Hash", 1, 0}, {nullptr, 0, 1.5f},
       {nullptr, 0, 1.0f}, {"Key Keypad 4", 1, 0}, {"Key Keypad 5", 1, 0}, {"Key Keypad 6", 1, 0},
       {"Key Keypad Minus", 1, 0}},
      {{"Key Shift Lock", 1.75f, 0}, {"Key A", 1, 0}, {"Key S", 1, 0}, {"Key D", 1, 0}, {"Key F", 1, 0},
       {"Key G", 1, 0}, {"Key H", 1, 0}, {"Key J", 1, 0}, {"Key K", 1, 0}, {"Key L", 1, 0},
       {"Key Semicolon", 1, 0}, {"Key Colon", 1, 0}, {"Key Return", 1.75f, 0}, {nullptr, 0, 2.0f},
       {nullptr, 0, 1.0f}, {"Key Keypad 1", 1, 0}, {"Key Keypad 2", 1, 0}, {"Key Keypad 3", 1, 0},
       {"Key Keypad 00", 1, 0}, {nullptr, 0, 0}},
      {{"Key Shift", 2.0f, 0}, {"Key Z", 1, 0}, {"Key X", 1, 0}, {"Key C", 1, 0}, {"Key V", 1, 0},
       {"Key B", 1, 0}, {"Key N", 1, 0}, {"Key M", 1, 0}, {"Key Comma", 1, 0}, {"Key Period", 1, 0},
       {"Key Slash", 1, 0}, {"Key Right Shift", 2.0f, 0}, {nullptr, 0, 0}, {nullptr, 0, 1.0f},
       {nullptr, 0, 1.0f}, {"Key Keypad 0", 1, 0}, {"Key Keypad Comma", 1, 0}, {nullptr, 0, 0},
       {nullptr, 0, 0}, {nullptr, 0, 0}},
      {{"Key Clrln", 1.5f, 0}, {"Key Space", 6, 0}, {"Key Left", 1, 0}, {"Key Down", 1, 0}, {"Key Up", 1, 0},
       {"Key Right", 1, 0}, {nullptr, 0, 0}, {nullptr, 0, 0}, {nullptr, 0, 0}, {nullptr, 0, 0},
       {nullptr, 0, 0}, {nullptr, 0, 0}, {nullptr, 0, 0}, {nullptr, 0, 0}, {nullptr, 0, 0},
       {nullptr, 0, 0}, {nullptr, 0, 0}, {nullptr, 0, 0}, {nullptr, 0, 0}, {nullptr, 0, 0}},
  };

  std::vector<emu::KeyboardRow> rows;
  for (const auto& row : kRows) {
    emu::KeyboardRow out;
    out.indent = row[0].indent;
    for (const auto& entry : row) {
      if (entry.control == nullptr) {
        continue;
      }
      const Key* found = nullptr;
      for (const auto& key : keys()) {
        if (std::string(key.control) == entry.control) {
          found = &key;
          break;
        }
      }
      if (found == nullptr) {
        continue;
      }
      emu::KeyCap cap;
      cap.control = found->control;
      cap.label = found->main;
      cap.width = entry.width;
      cap.modifier = found->modifier;
      cap.legends.push_back({emu::KeyLegend::Place::Main, found->main, 0, 0, false});
      if (found->alt[0] != '\0') {
        cap.legends.push_back({emu::KeyLegend::Place::TopRight, found->alt, 0, 0, false});
      }
      out.keys.push_back(std::move(cap));
    }
    rows.push_back(std::move(out));
  }
  return rows;
}

} // namespace vitrine::cores::p2000t
