// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Sandro Ronco
// Derived from: MAME @ db241df3f0
//               src/mame/philips/vg5k.cpp (the input ports: the keys' ports, bits and character legends)
//               and the ROM's keyboard translation tables
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/vg5000/keyboard.h"

#include <string>

namespace vitrine::cores::vg5000 {

namespace {

Key make(const char* control, int port, int bit, const char* main, const char* symbol = "", const char* accent = "",
         const char* keyword = "", float width = 1.0f, bool modifier = false, bool direct = false) {
  Key key;
  key.control = control;
  key.port = port;
  key.bit = bit;
  key.main = main;
  key.symbol = symbol;
  key.accent = accent;
  key.keyword = keyword;
  key.width = width;
  key.modifier = modifier;
  key.direct = direct;
  return key;
}

} // namespace

const std::vector<Key>& keys() {
  static const std::vector<Key> kKeys = {
      // port 0x80 (ROW1)
      make("Key List", 0x80, 0, "LIST", "EFFE"),
      make("Key Shift", 0x80, 2, "MAJ", "", "", "", 1.5f, true),
      make("Key Left", 0x80, 3, "\xE2\x86\x90"),
      make("Key Right", 0x80, 4, "\xE2\x86\x92"),
      make("Key Down", 0x80, 5, "\xE2\x86\x93"),
      make("Key Ctrl", 0x80, 6, "CTRL", "ACCENT", "", "", 1.5f, true),
      make("Key Insert", 0x80, 7, "INSC", "INSL"),
      // port 0x81 (ROW2)
      make("Key Run Stop", 0x81, 0, "RUN STOP", "", "", "", 1.5f),
      make("Key Q", 0x81, 1, "Q", "", "", "RESTORE"),
      make("Key Space", 0x81, 2, "ESPACE", "", "", "", 6.0f),
      make("Key Caps Lock", 0x81, 3, "LCK", "", "", "", 1.5f),
      make("Key Return", 0x81, 5, "RET", "", "", "", 1.5f),
      make("Key Up", 0x81, 6, "\xE2\x86\x91"),
      make("Key A", 0x81, 7, "A", "", "", "CLOAD"),
      // port 0x82 (ROW3)
      make("Key W", 0x82, 0, "W", "", "", "MID$"),
      make("Key X", 0x82, 1, "X", "", "", "CURSORX"),
      make("Key C", 0x82, 2, "C", "", "", "CLEAR"),
      make("Key V", 0x82, 3, "V", "", "", "RIGHT$"),
      make("Key B", 0x82, 4, "B", "", "", "CSAVE"),
      make("Key 1", 0x82, 5, "1", "#", "\xC3\xA2"),
      make("Key Colon", 0x82, 6, ":", "*", "", "RENUM"),
      make("Key Z", 0x82, 7, "Z", "", "", "SETET"),
      // port 0x83 (ROW4)
      make("Key S", 0x83, 0, "S", "", "", "SOUND"),
      make("Key E", 0x83, 1, "E", "", "", "SETEG"),
      make("Key 3", 0x83, 2, "3", "\"", "\xC3\xAA"),
      make("Key 4", 0x83, 3, "4", "\xC2\xA3", "\xC3\xAF"),
      make("Key 5", 0x83, 4, "5", "$", "\xC3\xB9"),
      make("Key 6", 0x83, 5, "6", "%", "\xC3\xB4"),
      make("Key 2", 0x83, 6, "2", "!", "\xC3\xA9"),
      make("Key Semicolon", 0x83, 7, ";", "@", "", "AUTO"),
      // port 0x84 (ROW5)
      make("Key Divide", 0x84, 0, "\xC3\xB7", "_"),
      make("Key Multiply", 0x84, 1, "\xC3\x97", "|"),
      make("Key F", 0x84, 2, "F", "", "", "FOR"),
      make("Key G", 0x84, 3, "G", "", "", "GOTO"),
      make("Key U", 0x84, 4, "U", "", "", "LEFT$"),
      make("Key I", 0x84, 5, "I", "", "", "INIT"),
      make("Key O", 0x84, 6, "O", "", "", "READ"),
      make("Key P", 0x84, 7, "P", "", "", "POKE"),
      // port 0x85 (ROW6)
      make("Key 0", 0x85, 1, "0", ")", "\xC3\xA0"),
      make("Key Bracket", 0x85, 2, "]", "[", "", "FRE"),
      make("Key Ellipsis", 0x85, 3, "\xE2\x80\xA6", "\xCF\x80", "", "REM"),
      make("Key Comma", 0x85, 4, ",", "/", "", "LOAD"),
      make("Key 7", 0x85, 5, "7", "&", "\xC3\xA8"),
      make("Key 8", 0x85, 6, "8", "'", "\xC3\xBB"),
      make("Key 9", 0x85, 7, "9", "(", "\xC3\xA7"),
      // port 0x86 (ROW7)
      make("Key Minus", 0x86, 0, "-", "?"),
      make("Key Plus", 0x86, 1, "+", "."),
      make("Key R", 0x86, 2, "R", "", "", "RUN"),
      make("Key T", 0x86, 3, "T", "", "", "CHR$"),
      make("Key Y", 0x86, 4, "Y", "", "", "CURSORY"),
      make("Key Less", 0x86, 5, "<", ">", "", "SAVE"),
      make("Key Print", 0x86, 6, "PRT", "", "", "PLAY"),
      make("Key D", 0x86, 7, "D", "", "", "DATA"),
      // port 0x87 (ROW8)
      make("Key Equals", 0x87, 0, "=", "^"),
      make("Key Delete", 0x87, 1, "EFFC", "EFFL"),
      make("Key N", 0x87, 2, "N", "", "", "NEXT"),
      make("Key J", 0x87, 3, "J", "", "", "RETURN"),
      make("Key H", 0x87, 4, "H", "", "", "GOSUB"),
      make("Key K", 0x87, 5, "K", "", "", "DIM"),
      make("Key L", 0x87, 6, "L", "", "", "LIST"),
      make("Key M", 0x87, 7, "M", "", "", "INPUT"),
      // a second MAJ key, wired to the same matrix bit as the left one (63 keys in all)
      make("Key Right Shift", 0x80, 2, "MAJ", "", "", "", 1.75f, true),
      // the direct DELTA key (NMI)
      make("Key Delta", 0, 0, "DELTA", "", "", "", 1.25f, true, true),
  };
  return kKeys;
}

std::vector<emu::KeyboardRow> keyboard_rows() {
  // The rows as the VG-5000 lays them out: the number row; AZERTY; QSDF... with LCK and RET; the WXCV row
  // between the two MAJ keys; the bottom row with CTRL, ESPACE and the cursor keys.
  static const struct {
    const char* control;
    float width;
    float indent;
  } kRows[][16] = {
      {{"Key Minus", 1, 0.25f}, {"Key 1", 1, 0}, {"Key 2", 1, 0}, {"Key 3", 1, 0}, {"Key 4", 1, 0},
       {"Key 5", 1, 0}, {"Key 6", 1, 0}, {"Key 7", 1, 0}, {"Key 8", 1, 0}, {"Key 9", 1, 0},
       {"Key 0", 1, 0}, {"Key Multiply", 1, 0}, {"Key Equals", 1, 0}, {"Key Delete", 1, 0},
       {nullptr, 0, 0}, {nullptr, 0, 0}},
      {{"Key Divide", 1, 0.25f}, {"Key A", 1, 0}, {"Key Z", 1, 0}, {"Key E", 1, 0}, {"Key R", 1, 0},
       {"Key T", 1, 0}, {"Key Y", 1, 0}, {"Key U", 1, 0}, {"Key I", 1, 0}, {"Key O", 1, 0},
       {"Key P", 1, 0}, {"Key Less", 1, 0}, {"Key Plus", 1, 0}, {"Key Print", 1, 0},
       {nullptr, 0, 0}, {nullptr, 0, 0}},
      {{"Key Caps Lock", 1.5f, 0}, {"Key Q", 1, 0}, {"Key S", 1, 0}, {"Key D", 1, 0}, {"Key F", 1, 0},
       {"Key G", 1, 0}, {"Key H", 1, 0}, {"Key J", 1, 0}, {"Key K", 1, 0}, {"Key L", 1, 0},
       {"Key M", 1, 0}, {"Key Colon", 1, 0}, {"Key Semicolon", 1, 0}, {"Key Return", 1.5f, 0},
       {nullptr, 0, 0}, {nullptr, 0, 0}},
      {{"Key Shift", 1.75f, 0}, {"Key W", 1, 0}, {"Key X", 1, 0}, {"Key C", 1, 0}, {"Key V", 1, 0},
       {"Key B", 1, 0}, {"Key N", 1, 0}, {"Key Comma", 1, 0}, {"Key Bracket", 1, 0},
       {"Key Ellipsis", 1, 0}, {"Key Right Shift", 1.75f, 0}, {nullptr, 0, 0}, {nullptr, 0, 0},
       {nullptr, 0, 0}, {nullptr, 0, 0}, {nullptr, 0, 0}},
      {{"Key Ctrl", 1.5f, 0}, {"Key List", 1, 0}, {"Key Run Stop", 1.5f, 0}, {"Key Insert", 1, 0},
       {"Key Space", 6, 0}, {"Key Delta", 1.25f, 0}, {"Key Left", 1, 0}, {"Key Down", 1, 0},
       {"Key Up", 1, 0}, {"Key Right", 1, 0}, {nullptr, 0, 0}, {nullptr, 0, 0}, {nullptr, 0, 0},
       {nullptr, 0, 0}, {nullptr, 0, 0}, {nullptr, 0, 0}},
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
      if (found->keyword[0] != '\0') {
        cap.legends.push_back({emu::KeyLegend::Place::Above, found->keyword, 0, 0, false});
      }
      if (found->symbol[0] != '\0') {
        cap.legends.push_back({emu::KeyLegend::Place::TopRight, found->symbol, 0, 0, false});
      }
      cap.legends.push_back({emu::KeyLegend::Place::Main, found->main, 0, 0, false});
      if (found->accent[0] != '\0') {
        cap.legends.push_back({emu::KeyLegend::Place::Below, found->accent, 0, 0, false});
      }
      out.keys.push_back(std::move(cap));
    }
    rows.push_back(std::move(out));
  }
  return rows;
}

} // namespace vitrine::cores::vg5000
