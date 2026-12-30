// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/vtech/vtech1.cpp (the input ports: the key rows, columns and legends)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.

// The VZ-200/VZ-300 keyboard: 45 keys in the ROM's eight address rows by six data columns, with the legends the
// machine prints on them. MAME's vtech1 input ports give every key's row and bit and its three legends; the
// VZ-200 Technical Reference Manual's matrix table (section 3) and the photographs of the keyboard fix the
// physical rows used by the on-screen keyboard.

#include "cores/vtech/keyboard.h"

#include <string>

namespace vitrine::cores::vtech {

namespace {

// The key list. Columns are the data bits D0-D5 the ROM reads while an address line is low; the row is that
// address line (A0-A7 of &6800-&6FFF).
Key make(const char* control, int row, int column, const char* main, const char* symbol, const char* keyword,
         const char* function, float width = 1.0f, bool modifier = false) {
  Key key;
  key.control = control;
  key.row = row;
  key.column = column;
  key.main = main;
  key.symbol = symbol;
  key.keyword = keyword;
  key.function = function;
  key.width = width;
  key.modifier = modifier;
  return key;
}

} // namespace

const std::vector<Key>& keys() {
  static const std::vector<Key> kKeys = {
      // row 0: &68FE
      make("Key R", 0, 5, "R", "", "RETURN", "LEFT$"), make("Key Q", 0, 4, "Q", "", "FOR", "CHR$"),
      make("Key E", 0, 3, "E", "", "NEXT", "LEN("), make("Key W", 0, 1, "W", "", "TO", "VAL("),
      make("Key T", 0, 0, "T", "", "THEN", "MID$"),
      // row 1: &68FD
      make("Key F", 1, 5, "F", "", "GOSUB", "RND("), make("Key A", 1, 4, "A", "", "MODE(", "ASC("),
      make("Key D", 1, 3, "D", "", "DIM", "RESTORE"), make("Key Ctrl", 1, 2, "CTRL", "", "", "", 1.5f, true),
      make("Key S", 1, 1, "S", "", "STEP", "STR$("), make("Key G", 1, 0, "G", "", "GOTO", "STOP"),
      // row 2: &68FB
      make("Key V", 2, 5, "V", "", "LPRINT", "USR"), make("Key Z", 2, 4, "Z", "", "PEEK(", "INP"),
      make("Key C", 2, 3, "C", "", "CONT", "COPY"), make("Key Shift", 2, 2, "SHIFT", "", "", "", 1.5f, true),
      make("Key X", 2, 1, "X", "", "POKE", "OUT"), make("Key B", 2, 0, "B", "", "LLIST", "SOUND"),
      // row 3: &68F7
      make("Key 4", 3, 5, "4", "$", "VERIFY", "ATN("), make("Key 1", 3, 4, "1", "!", "CSAVE", "SIN("),
      make("Key 3", 3, 3, "3", "#", "CRUN", "TAN("), make("Key 2", 3, 1, "2", "\"", "CLOAD", "COS("),
      make("Key 5", 3, 0, "5", "%", "LIST", "LOG("),
      // row 4: &68EF
      make("Key M", 4, 5, "M", "\\", "", "\xE2\x86\x90"), make("Key Space", 4, 4, "SPACE", "~", "", "\xE2\x86\x93"),
      make("Key Comma", 4, 3, ",", "<", "", "\xE2\x86\x92"), make("Key Period", 4, 1, ".", ">", "", "\xE2\x86\x91"),
      make("Key N", 4, 0, "N", "^", "COLOR", "USING"),
      // row 5: &68DF
      make("Key 7", 5, 5, "7", "'", "END", "SGN("), make("Key 0", 5, 4, "0", "@", "DATA", "INT("),
      make("Key 8", 5, 3, "8", "(", "NEW", "SQR("), make("Key Minus", 5, 2, "-", "=", "", "BREAK"),
      make("Key 9", 5, 1, "9", ")", "READ", "ABS("), make("Key 6", 5, 0, "6", "&", "RUN", "EXP("),
      // row 6: &68BF
      make("Key U", 6, 5, "U", "", "IF", "INKEY$"), make("Key P", 6, 4, "P", "]", "PRINT", "NOT"),
      make("Key I", 6, 3, "I", "", "INPUT", "AND"), make("Key Return", 6, 2, "RETURN", "", "", "FUNCTION", 1.5f),
      make("Key O", 6, 1, "O", "[", "LET", "OR"), make("Key Y", 6, 0, "Y", "", "ELSE", "RIGHT$("),
      // row 7: &687F
      make("Key J", 7, 5, "J", "", "REM", "RESET"), make("Key Semicolon", 7, 4, ";", "+", "", "RUBOUT"),
      make("Key K", 7, 3, "K", "/", "TAB(", "POINT"), make("Key Colon", 7, 2, ":", "*", "", "INVERSE"),
      make("Key L", 7, 1, "L", "?", "", "INSERT"), make("Key H", 7, 0, "H", "", "CLS", "SET"),
  };
  return kKeys;
}

std::vector<emu::KeyboardRow> keyboard_rows() {
  // The rows as the keys sit on the VZ200 (Disk smith vz200 front.jpg, ui/models/README.md): the digits; CTRL
  // before Q with RETURN after P; SHIFT before A with ; and : after L; then Z to the full stop with SPACE at the
  // row's end. There is no long space bar: SPACE is a key at the bottom right.
  static const struct {
    const char* control;
    float width;
    float indent;
  } kRows[][12] = {
      {{"Key 1", 1, 0.75f}, {"Key 2", 1, 0}, {"Key 3", 1, 0}, {"Key 4", 1, 0}, {"Key 5", 1, 0}, {"Key 6", 1, 0},
       {"Key 7", 1, 0}, {"Key 8", 1, 0}, {"Key 9", 1, 0}, {"Key 0", 1, 0}, {"Key Minus", 1, 0}, {nullptr, 0, 0}},
      {{"Key Ctrl", 1.25f, 0}, {"Key Q", 1, 0}, {"Key W", 1, 0}, {"Key E", 1, 0}, {"Key R", 1, 0}, {"Key T", 1, 0},
       {"Key Y", 1, 0}, {"Key U", 1, 0}, {"Key I", 1, 0}, {"Key O", 1, 0}, {"Key P", 1, 0}, {"Key Return", 1.5f, 0}},
      {{"Key Shift", 1.5f, 0}, {"Key A", 1, 0}, {"Key S", 1, 0}, {"Key D", 1, 0}, {"Key F", 1, 0}, {"Key G", 1, 0},
       {"Key H", 1, 0}, {"Key J", 1, 0}, {"Key K", 1, 0}, {"Key L", 1, 0}, {"Key Semicolon", 1, 0}, {"Key Colon", 1, 0}},
      {{"Key Z", 1, 1.75f}, {"Key X", 1, 0}, {"Key C", 1, 0}, {"Key V", 1, 0}, {"Key B", 1, 0}, {"Key N", 1, 0},
       {"Key M", 1, 0}, {"Key Comma", 1, 0}, {"Key Period", 1, 0}, {"Key Space", 2, 0}, {nullptr, 0, 0},
       {nullptr, 0, 0}},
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
        continue;  // (a typo would show as a gap; the tests check every key is in a row)
      }
      emu::KeyCap cap;
      cap.control = found->control;
      cap.label = found->main;
      cap.width = entry.width;
      cap.modifier = found->modifier;
      if (found->symbol[0] != '\0') {
        cap.legends.push_back({emu::KeyLegend::Place::TopRight, found->symbol, 0, 0, false});
      }
      if (found->keyword[0] != '\0') {
        cap.legends.push_back({emu::KeyLegend::Place::Above, found->keyword, 0, 0, false});
      }
      cap.legends.push_back({emu::KeyLegend::Place::Main, found->main, 0, 0, false});
      if (found->function[0] != '\0') {
        cap.legends.push_back({emu::KeyLegend::Place::Below, found->function, 0, 0, false});
      }
      out.keys.push_back(std::move(cap));
    }
    rows.push_back(std::move(out));
  }
  return rows;
}

} // namespace vitrine::cores::vtech
