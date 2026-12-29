// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Robbbert, Nigel Barnes
// Derived from: MAME @ db241df3f0 src/mame/camputers/camplynx.cpp (the input ports: the keyboard matrix and the
//               keys' legends)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The keyboard as the review's photographs show it (PCW, March 1983: a grey case, white lettering on the
// character keys and red lettering on the control keys; 57 keys). The rows are the machine's rows, left to
// right: the typewriter's four rows with the number row shifted half a key to the right, and the control keys
// on each side - CONTROL, the up and down arrows, SHIFT LOCK and SHIFT on the left; BREAK, DELETE, the left and
// right arrows, SHIFT and RETURN on the right. The keyword printed below each letter is the BASIC word it
// shortcuts (MAME's camplynx input names: "C CONT", "P PROC" and so on).

#include "cores/lynx/keyboard.h"

#include <utility>

namespace vitrine::cores::lynx {

namespace {

using emu::KeyCap;
using emu::KeyLegend;
using emu::KeyboardRow;

// The red legend of a control key.
KeyCap control_key(std::string control, std::string label, float width = 1.0f, bool sticky = false) {
  KeyCap key;
  key.control = std::move(control);
  key.label = std::move(label);
  key.width = width;
  key.sticky = sticky;
  key.accent = true;
  return key;
}

// A character key: its character, the shifted symbol printed above it and the keyword printed below it.
KeyCap character_key(std::string control, std::string main, std::string shifted = {}, std::string keyword = {},
                     float width = 1.0f) {
  KeyCap key;
  key.control = std::move(control);
  key.label = main;
  key.alt = shifted;
  key.width = width;
  if (!shifted.empty()) {
    key.legends.push_back({KeyLegend::Place::TopRight, std::move(shifted), 0, 0, false});
  }
  key.legends.insert(key.legends.begin(), {KeyLegend::Place::Main, main, 0, 0, false});
  if (!keyword.empty()) {
    key.legends.push_back({KeyLegend::Place::Below, std::move(keyword), 0, 0, false});
  }
  return key;
}

KeyCap arrow(std::string control, std::string label) {
  KeyCap key;
  key.control = std::move(control);
  key.label = std::move(label);
  key.accent = true;
  return key;
}

} // namespace

std::vector<KeyboardRow> keyboard_rows() {
  std::vector<KeyboardRow> rows;

  // The number row: shifted half a key right, then BREAK and DELETE at the top right of the case.
  rows.push_back(KeyboardRow{{character_key("Key 1", "1", "!"),
                              character_key("Key 2", "2", "\""),
                              character_key("Key 3", "3", "#"),
                              character_key("Key 4", "4", "$"),
                              character_key("Key 5", "5", "%"),
                              character_key("Key 6", "6", "&"),
                              character_key("Key 7", "7", "'"),
                              character_key("Key 8", "8", "("),
                              character_key("Key 9", "9", ")"),
                              character_key("Key 0", "0", "", "", 1.0f),
                              character_key("Key Minus", "-", "="),
                              character_key("Key At", "@", "\\"),
                              character_key("Key Bracket Right", "]"),
                              control_key("Key Break", "BREAK", 1.4f),
                              control_key("Key Delete", "DELETE", 1.4f)},
                             0.5f});

  // The Q row: CONTROL on the left, then the letters; the ':' key carries '*', the '[' key sits at the end,
  // and the right arrow key is on the right of the case.
  rows.push_back(KeyboardRow{{control_key("Key Control", "CONTROL", 1.5f),
                              character_key("Key Q", "Q", "", "REM"),
                              character_key("Key W", "W", "", "WHILE"),
                              character_key("Key E", "E", "", "DATA"),
                              character_key("Key R", "R", "", "REPEAT"),
                              character_key("Key T", "T", "", "TRACE"),
                              character_key("Key Y", "Y", "", "RUN"),
                              character_key("Key U", "U", "", "UNTIL"),
                              character_key("Key I", "I", "", "INPUT"),
                              character_key("Key O", "O", "", "ENDPROC"),
                              character_key("Key P", "P", "£", "PROC"),
                              character_key("Key Colon", ":", "*"),
                              character_key("Key Bracket Left", "["),
                              arrow("Key Right", "RIGHT")},
                             0.0f});

  // The A row: the up arrow on the left, then home row; '.' carries '>', '/' carries '?' (the key marked
  // ':' and '*' above it), and the left arrow key is on the right of the case.
  rows.push_back(KeyboardRow{{arrow("Key Up", "UP"),
                              character_key("Key A", "A", "", "AUTO"),
                              character_key("Key S", "S", "", "STOP"),
                              character_key("Key D", "D", "", "DEL"),
                              character_key("Key F", "F", "", "DEFPROC"),
                              character_key("Key G", "G", "", "GOTO"),
                              character_key("Key H", "H", "", "GOSUB"),
                              character_key("Key J", "J", "", "LABEL"),
                              character_key("Key K", "K", "", "MON"),
                              character_key("Key L", "L", "", "LIST"),
                              character_key("Key Semicolon", ";", "+"),
                              character_key("Key Period", ".", ">"),
                              character_key("Key Slash", "/", "?"),
                              arrow("Key Left", "LEFT")},
                             0.0f});

  // The bottom row: the down arrow, SHIFT LOCK and SHIFT on the left; the long space bar, a second SHIFT and
  // RETURN on the right.
  rows.push_back(KeyboardRow{{arrow("Key Down", "DOWN"),
                              control_key("Key Shift Lock", "SHIFT LOCK", 1.4f, true),
                              control_key("Key Shift", "SHIFT", 1.5f),
                              character_key("Key Z", "Z", "", "RESTORE"),
                              character_key("Key X", "X", "", "WEND"),
                              character_key("Key C", "C", "", "CONT"),
                              character_key("Key V", "V", "", "VERIFY"),
                              character_key("Key B", "B", "", "BEEP"),
                              character_key("Key N", "N", "", "NEXT"),
                              character_key("Key M", "M", "", "RETURN"),
                              character_key("Key Comma", ",", "<"),
                              character_key("Key Space", "", "", "", 5.0f),
                              control_key("Key Shift", "SHIFT", 1.5f),
                              control_key("Key Return", "RETURN", 1.7f)},
                             0.0f});
  return rows;
}

std::vector<std::string> key_controls() {
  std::vector<std::string> out;
  for (const auto& key : kMatrix) {
    out.emplace_back(key.control);
  }
  for (const auto& key : kMatrixLine9) {
    out.emplace_back(key.control);
  }
  // SHIFT LOCK has no line of its own: the machine's keyboard latches SHIFT
  out.emplace_back("Key Shift Lock");
  return out;
}

} // namespace vitrine::cores::lynx
