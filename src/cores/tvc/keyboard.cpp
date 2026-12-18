// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/tvc/keyboard.h"

#include <array>
#include <string>

namespace vitrine::cores::tvc {

namespace {

// Keys for a matrix position (row, bit): control name, main legend, shift legend, width and flags.
struct Cell {
  int row;
  int bit;
  const char* name;
  const char* legend;
  const char* alt;
  float width;
  bool modifier;
};

// clang-format off
const std::array<Cell, 78> kCells{{
    // row 0: the left part of the number row and the three accented keys on its right
    {0, 6, "Key 1", "1", "'", 1.0f, false},
    {0, 2, "Key 2", "2", "\"", 1.0f, false},
    {0, 1, "Key 3", "3", "+", 1.0f, false},
    {0, 7, "Key 4", "4", "!", 1.0f, false},
    {0, 0, "Key 5", "5", "%", 1.0f, false},
    {0, 4, "Key 6", "6", "/", 1.0f, false},
    {1, 7, "Key 7", "7", "=", 1.0f, false},
    {1, 1, "Key 8", "8", "(", 1.0f, false},
    {1, 2, "Key 9", "9", ")", 1.0f, false},
    {0, 3, "Key 0", "0", "&", 1.0f, false},
    {0, 5, "Key I Acute", "í", "Í", 1.0f, false},
    {1, 5, "Key O Acute", "ó", "Ó", 1.0f, false},
    {1, 6, "Key O Diaeresis", "ö", "Ö", 1.0f, false},
    {1, 3, "Key U Diaeresis", "ü", "Ü", 1.0f, false},
    {5, 6, "Key E Acute", "é", "É", 1.0f, false},
    {5, 5, "Key U Double Acute", "ű", "Ű", 1.0f, false},
    {5, 3, "Key A Acute", "á", "Á", 1.0f, false},
    {3, 3, "Key O Double Acute", "ő", "Ő", 1.0f, false},
    {3, 5, "Key U Acute", "ú", "Ú", 1.0f, false},
    // letters, Hungarian QWERTZ
    {2, 6, "Key Q", "q", "Q", 1.0f, false},
    {2, 2, "Key W", "w", "W", 1.0f, false},
    {2, 1, "Key E", "e", "E", 1.0f, false},
    {2, 7, "Key R", "r", "R", 1.0f, false},
    {2, 0, "Key T", "t", "T", 1.0f, false},
    {2, 4, "Key Z", "z", "Z", 1.0f, false},
    {3, 7, "Key U", "u", "U", 1.0f, false},
    {3, 1, "Key I", "i", "I", 1.0f, false},
    {3, 2, "Key O", "o", "O", 1.0f, false},
    {3, 6, "Key P", "p", "P", 1.0f, false},
    {4, 6, "Key A", "a", "A", 1.0f, false},
    {4, 2, "Key S", "s", "S", 1.0f, false},
    {4, 1, "Key D", "d", "D", 1.0f, false},
    {4, 7, "Key F", "f", "F", 1.0f, false},
    {4, 0, "Key G", "g", "G", 1.0f, false},
    {4, 4, "Key H", "h", "H", 1.0f, false},
    {5, 7, "Key J", "j", "J", 1.0f, false},
    {5, 1, "Key K", "k", "K", 1.0f, false},
    {5, 2, "Key L", "l", "L", 1.0f, false},
    {6, 6, "Key Y", "y", "Y", 1.0f, false},
    {6, 2, "Key X", "x", "X", 1.0f, false},
    {6, 1, "Key C", "c", "C", 1.0f, false},
    {6, 7, "Key V", "v", "V", 1.0f, false},
    {6, 0, "Key B", "b", "B", 1.0f, false},
    {6, 4, "Key N", "n", "N", 1.0f, false},
    {7, 7, "Key M", "m", "M", 1.0f, false},
    // punctuation and symbols
    {7, 1, "Key Comma", ",", "?", 1.0f, false},
    {7, 2, "Key Period", ".", ":", 1.0f, false},
    {7, 6, "Key Minus", "-", "_", 1.0f, false},
    {1, 0, "Key Caret", "^", "~", 1.0f, false},
    {2, 5, "Key At", "@", "`", 1.0f, false},
    {2, 3, "Key Semicolon", ";", "$", 1.0f, false},
    {4, 5, "Key Less", "<", ">", 1.0f, false},
    {4, 3, "Key Backslash", "\\", "|", 1.0f, false},
    {3, 4, "Key Bracket Left", "[", "{", 1.0f, false},
    {3, 0, "Key Bracket Right", "]", "}", 1.0f, false},
    {1, 4, "Key Asterisk", "*", "#", 1.0f, false},
    {7, 5, "Key Space", "SPACE", "", 6.0f, false},
    {5, 4, "Key Return", "RETURN", "", 1.5f, false},
    {5, 0, "Key Delete", "DEL", "", 1.0f, false},
    {7, 3, "Key Escape", "ESC", "", 1.0f, false},
    // modifiers and cursor/editing/function keys
    {6, 3, "Key Shift", "SHIFT", "", 1.5f, true},
    {7, 4, "Key Control", "CTRL", "", 1.0f, true},
    {7, 0, "Key Alt", "ALT", "", 1.0f, true},
    {6, 5, "Key Shift Lock", "LOCK", "", 1.0f, true},
    {8, 6, "Key Up", "UP", "", 1.0f, false},
    {8, 5, "Key Down", "DOWN", "", 1.0f, false},
    {8, 1, "Key Left", "LEFT", "", 1.0f, false},
    {8, 2, "Key Right", "RIGHT", "", 1.0f, false},
    {8, 0, "Key Insert", "INS", "", 1.0f, false},
    {8, 3, "Key Home", "HOME", "", 1.0f, false},
    {8, 4, "Key Clear", "CLR", "", 1.0f, false},
    {9, 1, "Key F1", "F1", "", 1.0f, false},
    {9, 2, "Key F2", "F2", "", 1.0f, false},
    {9, 3, "Key F3", "F3", "", 1.0f, false},
    {9, 4, "Key F4", "F4", "", 1.0f, false},
    {9, 5, "Key F5", "F5", "", 1.0f, false},
    {9, 6, "Key F6", "F6", "", 1.0f, false},
    {9, 0, "Key Extra", "C", "", 1.0f, false},
}};
// clang-format on

const Cell* find(std::string_view control) {
  for (const auto& c : kCells) {
    if (control == c.name) {
      return &c;
    }
  }
  return nullptr;
}

emu::KeyCap cap(const char* control) {
  emu::KeyCap k;
  k.control = control;
  if (const Cell* c = find(control)) {
    k.label = c->legend;
    k.alt = c->alt;
    k.width = c->width;
    k.modifier = c->modifier;
    k.sticky = c->modifier && std::string_view(control) == "Key Shift";
  }
  return k;
}

} // namespace

const std::vector<KeyDef>& matrix() {
  static const std::vector<KeyDef> keys = [] {
    std::vector<KeyDef> out;
    out.reserve(kCells.size());
    for (const auto& c : kCells) {
      KeyDef k;
      k.row = c.row;
      k.bit = c.bit;
      k.control = c.name;
      k.legend = c.legend;
      k.alt = c.alt;
      k.width = c.width;
      k.modifier = c.modifier;
      k.sticky = c.modifier && std::string_view(c.name) == "Key Shift";
      out.push_back(k);
    }
    return out;
  }();
  return keys;
}

std::vector<emu::KeyboardRow> keyboard_rows() {
  // The TVC's physical keyboard: number row with the Hungarian accented keys, QWERTZ rows,
  // the cursor/editing cluster and the function keys.
  using Row = emu::KeyboardRow;
  std::vector<Row> rows;
  auto add = [&](std::initializer_list<const char*> controls, float indent = 0.0f) {
    Row r;
    r.indent = indent;
    for (const char* c : controls) {
      r.keys.push_back(cap(c));
    }
    rows.push_back(std::move(r));
  };
  add({"Key Escape", "Key 1", "Key 2", "Key 3", "Key 4", "Key 5", "Key 6", "Key 7", "Key 8", "Key 9", "Key 0",
       "Key O Diaeresis", "Key U Diaeresis", "Key O Acute", "Key Delete"});
  add({"Key F1", "Key F2", "Key F3", "Key F4", "Key F5", "Key F6", "Key Caret", "Key At", "Key Bracket Left",
       "Key Bracket Right", "Key Less", "Key Semicolon", "Key Backslash", "Key Asterisk"});
  add({"Key Q", "Key W", "Key E", "Key R", "Key T", "Key Z", "Key U", "Key I", "Key O", "Key P", "Key O Double Acute",
       "Key U Acute"},
      1.0f);
  add({"Key A", "Key S", "Key D", "Key F", "Key G", "Key H", "Key J", "Key K", "Key L", "Key E Acute", "Key A Acute",
       "Key Return"},
      1.25f);
  add({"Key Shift", "Key U Double Acute", "Key I Acute", "Key Y", "Key X", "Key C", "Key V", "Key B", "Key N", "Key M",
       "Key Comma", "Key Period", "Key Minus", "Key Up"},
      1.0f);
  add({"Key Control", "Key Alt", "Key Shift Lock", "Key Space", "Key Left", "Key Down", "Key Right", "Key Insert",
       "Key Home", "Key Clear"},
      0.5f);
  return rows;
}

} // namespace vitrine::cores::tvc
