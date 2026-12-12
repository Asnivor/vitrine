// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <array>
#include <string_view>

namespace vitrine::cores::apple2 {

struct Key {
  const char* name;
  const char* binding;
  std::uint8_t normal, shifted;
  bool later = false;
};

inline constexpr Key kKeys[] = {
    {"Esc", "Escape", 27, 27},
    {"1", "1", '1', '!'},
    {"2", "2", '2', '@'},
    {"3", "3", '3', '#'},
    {"4", "4", '4', '$'},
    {"5", "5", '5', '%'},
    {"6", "6", '6', '^'},
    {"7", "7", '7', '&'},
    {"8", "8", '8', '*'},
    {"9", "9", '9', '('},
    {"0", "0", '0', ')'},
    {"Minus", "-", '-', '_'},
    {"Equals", "=", '=', '+'},
    {"Delete", "Delete", 127, 127, true},
    {"Tab", "Tab", 9, 9, true},
    {"Q", "Q", 'Q', 'Q'},
    {"W", "W", 'W', 'W'},
    {"E", "E", 'E', 'E'},
    {"R", "R", 'R', 'R'},
    {"T", "T", 'T', 'T'},
    {"Y", "Y", 'Y', 'Y'},
    {"U", "U", 'U', 'U'},
    {"I", "I", 'I', 'I'},
    {"O", "O", 'O', 'O'},
    {"P", "P", 'P', 'P'},
    {"Left Bracket", "[", '[', '{', true},
    {"Right Bracket", "]", ']', '}', true},
    {"Backslash", "\\", '\\', '|', true},
    {"A", "A", 'A', 'A'},
    {"S", "S", 'S', 'S'},
    {"D", "D", 'D', 'D'},
    {"F", "F", 'F', 'F'},
    {"G", "G", 'G', 'G'},
    {"H", "H", 'H', 'H'},
    {"J", "J", 'J', 'J'},
    {"K", "K", 'K', 'K'},
    {"L", "L", 'L', 'L'},
    {"Semicolon", ";", ';', ':'},
    {"Quote", "'", '\'', '"'},
    {"Return", "Return", 13, 13},
    {"Backquote", "`", '`', '~', true},
    {"Z", "Z", 'Z', 'Z'},
    {"X", "X", 'X', 'X'},
    {"C", "C", 'C', 'C'},
    {"V", "V", 'V', 'V'},
    {"B", "B", 'B', 'B'},
    {"N", "N", 'N', 'N'},
    {"M", "M", 'M', 'M'},
    {"Comma", ",", ',', '<'},
    {"Period", ".", '.', '>'},
    {"Slash", "/", '/', '?'},
    {"Space", "Space", ' ', ' '},
    {"Left", "Left, Backspace", 8, 8},
    {"Right", "Right", 21, 21},
    {"Up", "Up", 11, 11, true},
    {"Down", "Down", 10, 10, true},
};

inline std::string key_name(std::string_view key) { return "Key " + std::string(key); }

inline std::vector<emu::KeyboardRow> keyboard_rows(bool later) {
  const auto make = [](std::initializer_list<const char*> names) {
    emu::KeyboardRow row;
    for (const std::string_view name : names) {
      emu::KeyCap key;
      key.control = name == "Reset" ? "Reset" : key_name(name);
      key.label = name;
      key.sticky = name == "Shift" || name == "Ctrl" || name == "Open Apple" || name == "Closed Apple";
      key.modifier = key.sticky || name == "Caps Lock" || name == "Repeat";
      if (name == "Space")
        key.width = 6;
      if (name == "Return" || name == "Caps Lock" || name == "Open Apple" || name == "Closed Apple")
        key.width = 1.6f;
      for (const auto& physical : kKeys) {
        if (physical.name == name && physical.normal >= 32 && physical.normal < 127 && physical.normal != ' ') {
          key.label = static_cast<char>(physical.normal);
          if (physical.normal != physical.shifted)
            key.alt = static_cast<char>(physical.shifted);
          break;
        }
      }
      row.keys.push_back(std::move(key));
    }
    return row;
  };
  if (later) {
    return {
        make({"Esc", "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "Minus", "Equals", "Delete", "Reset"}),
        make({"Tab", "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "Left Bracket", "Right Bracket", "Backslash"}),
        make({"Ctrl", "A", "S", "D", "F", "G", "H", "J", "K", "L", "Semicolon", "Quote", "Return"}),
        make({"Shift", "Z", "X", "C", "V", "B", "N", "M", "Comma", "Period", "Slash", "Shift"}),
        make({"Caps Lock", "Open Apple", "Space", "Closed Apple", "Left", "Right", "Down", "Up"})};
  }
  return {make({"Esc", "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "Minus", "Equals", "Reset"}),
          make({"Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "Repeat", "Return"}),
          make({"Ctrl", "A", "S", "D", "F", "G", "H", "J", "K", "L", "Semicolon", "Quote"}),
          make({"Shift", "Z", "X", "C", "V", "B", "N", "M", "Comma", "Period", "Slash", "Left", "Right"}),
          make({"Space"})};
}

} // namespace vitrine::cores::apple2
