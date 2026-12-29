// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (C) Wilbert Pol, Kevin Thacker, Dirk Best
//
// Derived from: MAME @ db241df3f0 src/mame/amstrad/nc.cpp (GPL-2.0-or-later): which contact each key is on.

#include "cores/nc100/keyboard.h"

#include <string_view>

namespace vitrine::cores::nc100 {
namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;
constexpr std::uint8_t kYellow = MatrixKey::kAccent | MatrixKey::kSticky;

// The rows as they are on the machine (photographs, docs/nc100.md). Return is as tall as two of them. The third legend
// is the green one, for the calculator.
std::vector<MatrixRow> british_rows() {
  return {
      {{{"Key Stop", "Stop", "", "", 1, 2, "Escape", 1.0f, kModifier},
        {"Key 1", "1", "!", "", 2, 2, "1"},
        {"Key 2", "2", "\"", "", 3, 1, "2"},
        {"Key 3", "3", "£", "", 3, 0, "3"},
        {"Key 4", "4", "$", "", 4, 0, "4"},
        {"Key 5", "5", "%", "", 1, 6, "5"},
        {"Key 6", "6", "^", "MRC", 6, 0, "6"},
        {"Key 7", "7", "&", "7", 7, 1, "7"},
        {"Key 8", "8", "*", "8", 8, 0, "8"},
        {"Key 9", "9", "(", "9", 9, 1, "9"},
        {"Key 0", "0", ")", "÷", 9, 0, "0"},
        {"Key -", "-", "_", "±", 8, 1, "-"},
        {"Key =", "=", "+", "", 7, 0, "="},
        {"Key Delete Right", "Del→", "", "", 6, 2, "Delete", 1.0f, kModifier},
        {"Key Delete Left", "←Del", "", "", 9, 2, "Backspace", 1.0f, kModifier}}},
      {{{"Key Tab", "⇥", "", "", 2, 3, "Tab", 1.4f, kModifier},
        {"Key Q", "Q", "", "", 3, 2, "Q"},
        {"Key W", "W", "", "", 3, 3, "W"},
        {"Key E", "E", "", "", 3, 4, "E"},
        {"Key R", "R", "", "", 4, 6, "R"},
        {"Key T", "T", "", "", 5, 4, "T"},
        {"Key Y", "Y", "", "M+", 5, 5, "Y"},
        {"Key U", "U", "", "4", 7, 5, "U"},
        {"Key I", "I", "", "5", 8, 5, "I"},
        {"Key O", "O", "", "6", 9, 6, "O"},
        {"Key P", "P", "", "×", 9, 3, "P"},
        {"Key [", "[", "{", "%", 8, 3, "["},
        {"Key ]", "]", "}", "", 8, 2, "]"},
        {"Key Return", "↵", "", "", 0, 4, "Return", 1.6f, kModifier}}},
      {{{"Key Caps Lock", "Caps Lock", "", "", 2, 0, "CapsLock", 1.6f, kModifier},
        {"Key A", "A", "", "", 4, 4, "A"},
        {"Key S", "S", "", "", 3, 6, "S"},
        {"Key D", "D", "", "", 3, 7, "D"},
        {"Key F", "F", "", "", 4, 7, "F"},
        {"Key G", "G", "", "", 5, 6, "G"},
        {"Key H", "H", "", "M-", 6, 6, "H"},
        {"Key J", "J", "", "1", 8, 6, "J"},
        {"Key K", "K", "", "2", 7, 7, "K"},
        {"Key L", "L", "", "3", 9, 5, "L"},
        {"Key ;", ";", ":", "-", 9, 4, ";"},
        {"Key '", "'", "@", "√", 8, 4, "'"},
        {"Key #", "#", "~", "", 6, 4, "`"}}},
      {{{"Key Left Shift", "⇧", "", "", 0, 0, "Left Shift", 2.1f, kShift},
        {"Key Z", "Z", "", "", 4, 2, "Z"},
        {"Key X", "X", "", "", 4, 3, "X"},
        {"Key C", "C", "", "", 5, 7, "C"},
        {"Key V", "V", "", "", 5, 3, "V"},
        {"Key B", "B", "", "", 5, 2, "B"},
        {"Key N", "N", "", "CE", 6, 7, "N"},
        {"Key M", "M", "", "0", 7, 6, "M"},
        {"Key ,", ",", "<", "=", 8, 7, ","},
        {"Key .", ".", ">", ".", 9, 7, "."},
        {"Key /", "/", "?", "+", 6, 5, "/"},
        {"Key Right Shift", "⇧", "", "", 0, 1, "Right Shift", 1.7f, kShift},
        {"Key Up", "↑", "", "", 7, 3, "Up", 1.1f, kModifier}}},
      {{{"Key Function", "Function", "", "", 1, 0, "Left Alt", 2.0f, kYellow},
        {"Key Control", "Control", "", "", 1, 1, "Left Ctrl", 1.0f, kShift},
        {"Key Symbol", "Symbol", "", "", 2, 1, "Right Alt", 1.0f, kShift},
        {"Key Space", "", "", "", 1, 3, "Space", 5.9f},
        {"Key Backslash", "\\", "|", "", 7, 2, "\\"},
        {"Key Menu", "Menu", "Secret", "", 7, 4, "Right Ctrl", 1.0f, kModifier},
        {"Key Left", "←", "Word", "", 0, 3, "Left", 1.0f, kModifier},
        {"Key Right", "→", "Calc", "", 6, 3, "Right", 1.0f, kModifier},
        {"Key Down", "↓", "Diary", "", 6, 1, "Down", 1.0f, kModifier}}},
  };
}

struct Contact {
  const char* control;
  int line;
  int bit;
};
// Where the NC200 has a key elsewhere.
constexpr Contact kNc200Contacts[] = {
    {"Key 4", 0, 2}, {"Key 5", 2, 4}, {"Key 6", 2, 6}, {"Key 7", 4, 1},
    {"Key 8", 4, 0}, {"Key 9", 1, 7}, {"Key 0", 9, 1}, {"Key =", 7, 1},
};

std::vector<MatrixRow> rows(Country country, bool nc200) {
  auto table = british_rows();
  for (MatrixRow& row : table) {
    for (MatrixKey& key : row.keys) {
      for (const Legend& legend : legends(country)) {
        if (key.line == legend.line && key.bit == legend.bit) {
          key.label = legend.label;
          key.shifted = legend.shifted;
        }
      }
      for (const Contact& contact : kNc200Contacts) {
        if (nc200 && std::string_view(key.control) == contact.control) {
          key.line = contact.line;
          key.bit = contact.bit;
        }
      }
      if (nc200 && std::string_view(key.control) == "Key Up") {
        key.shifted = "Spread";
      }
    }
  }
  return table;
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, Country country, bool nc200)
    : keys_(controller, rows(country, nc200)) {}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(british_rows()); }

} // namespace vitrine::cores::nc100
