// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <array>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores::apple2 {

struct Key {
  const char* name;
  const char* binding;
  std::uint8_t normal, shifted;
  bool later = false, laser = false; // only on the IIe and later, only on the Laser 128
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
    {"F1", "F1", 0, 0, true, true},
    {"F2", "F2", 1, 1, true, true},
    {"F3", "F3", 2, 2, true, true},
    {"F4", "F4", 3, 3, true, true},
    {"F5", "F5", 4, 4, true, true},
    {"F6", "F6", 5, 5, true, true},
    {"F7", "F7", 6, 6, true, true},
    {"F8", "F8", 7, 7, true, true},
    {"F9", "F9", 12, 12, true, true},
    {"F10", "F10", 24, 24, true, true},
    {"Break", "End", 3, 3, true, true},
    {"Pause", "Home", 19, 19, true, true},
    {"Pad 0", "Keypad 0", '0', '0', true, true},
    {"Pad 1", "Keypad 1", '1', '1', true, true},
    {"Pad 2", "Keypad 2", '2', '2', true, true},
    {"Pad 3", "Keypad 3", '3', '3', true, true},
    {"Pad 4", "Keypad 4", '4', '4', true, true},
    {"Pad 5", "Keypad 5", '5', '5', true, true},
    {"Pad 6", "Keypad 6", '6', '6', true, true},
    {"Pad 7", "Keypad 7", '7', '7', true, true},
    {"Pad 8", "Keypad 8", '8', '8', true, true},
    {"Pad 9", "Keypad 9", '9', '9', true, true},
    {"Pad .", "Keypad .", '.', '.', true, true},
    {"Pad /", "Keypad /", '/', '/', true, true},
    {"Pad *", "Keypad *", '*', '*', true, true},
    {"Pad -", "Keypad -", '-', '-', true, true},
    {"Pad +", "Keypad +", '+', '+', true, true},
};
// The keys that every model but the Laser 128 stops at.
inline constexpr std::size_t kAppleKeys = 56;
static_assert(!kKeys[kAppleKeys - 1].laser && kKeys[kAppleKeys].laser);

// The Pravetz 82 and 8M: the letters of KOI-7, whose Cyrillic capitals are 32 codes above the Latin letters they sound
// like. The 82's plain keys give Cyrillic and its white LAT keys Latin; the 8M's plain keys give Latin and its KIR keys
// Cyrillic; each has a lock beside them (yellow on the 82, underlined on the 8M). Layouts from photographs of both
// machines (Wikimedia Commons, Pravetz-8-82.jpg and Pravetz-8M.jpg).
struct PravetzKey {
  const char* name;
  const char* binding;
  std::uint8_t plain, shifted; // on a letter's key the Latin and the Cyrillic code
  const char* cyrillic;        // the letter printed with the Latin one, or null
  bool on_82 = true, on_8m = true;
};

inline constexpr PravetzKey kPravetzKeys[] = {
    {"Esc", "Escape", 27, 27, nullptr},
    {"1", "1", '1', '!', nullptr},
    {"2", "2", '2', '"', nullptr},
    {"3", "3", '3', '#', nullptr},
    {"4", "4", '4', '$', nullptr},
    {"5", "5", '5', '%', nullptr},
    {"6", "6", '6', '&', nullptr},
    {"7", "7", '7', '\'', nullptr},
    {"8", "8", '8', '(', nullptr},
    {"9", "9", '9', ')', nullptr},
    {"0", "0", '0', '0', nullptr},
    {"Colon", "'", ':', '*', nullptr},
    {"Minus", "-", '-', '=', nullptr},
    {"Caret", "=, Right Alt+=", '^', '~', "\xD0\xA7"},
    {"Q", "Q", 'Q', 'q', "\xD0\xAF"},
    {"W", "W", 'W', 'w', "\xD0\x92"},
    {"E", "E", 'E', 'e', "\xD0\x95"},
    {"R", "R", 'R', 'r', "\xD0\xA0"},
    {"T", "T", 'T', 't', "\xD0\xA2"},
    {"Y", "Y", 'Y', 'y', "\xD0\xAB"},
    {"U", "U", 'U', 'u', "\xD0\xA3"},
    {"I", "I", 'I', 'i', "\xD0\x98"},
    {"O", "O", 'O', 'o', "\xD0\x9E"},
    {"P", "P", 'P', 'p', "\xD0\x9F"},
    {"At", "`", '@', '`', "\xD0\xAE"},
    {"Backslash", "\\", '\\', '|', "\xD0\xAD", false, true},
    {"Return", "Return", 13, 13, nullptr},
    {"A", "A", 'A', 'a', "\xD0\x90"},
    {"S", "S", 'S', 's', "\xD0\xA1"},
    {"D", "D", 'D', 'd', "\xD0\x94"},
    {"F", "F", 'F', 'f', "\xD0\xA4"},
    {"G", "G", 'G', 'g', "\xD0\x93"},
    {"H", "H", 'H', 'h', "\xD0\xA5"},
    {"J", "J", 'J', 'j', "\xD0\x99"},
    {"K", "K", 'K', 'k', "\xD0\x9A"},
    {"L", "L", 'L', 'l', "\xD0\x9B"},
    {"Semicolon", ";", ';', '+', nullptr},
    {"Left Bracket", "[", '[', '{', "\xD0\xA8"},
    {"Right Bracket", "]", ']', '}', "\xD0\xA9"},
    {"Down", "Down", 10, 10, nullptr, true, false},
    {"Delete", "Delete", 127, 127, nullptr, false, true},
    {"Z", "Z", 'Z', 'z', "\xD0\x97"},
    {"X", "X", 'X', 'x', "\xD0\xAC"},
    {"C", "C", 'C', 'c', "\xD0\xA6"},
    {"V", "V", 'V', 'v', "\xD0\x96"},
    {"B", "B", 'B', 'b', "\xD0\x91"},
    {"N", "N", 'N', 'n', "\xD0\x9D"},
    {"M", "M", 'M', 'm', "\xD0\x9C"},
    {"Comma", ",", ',', '<', nullptr},
    {"Period", ".", '.', '>', nullptr},
    {"Slash", "/", '/', '?', nullptr},
    {"Space", "Space", ' ', ' ', nullptr},
    // (the 82 has neither: MK+H and MK+U give their codes, and here they stay on the host's arrows)
    {"Left", "Left, Backspace", 8, 8, nullptr},
    {"Right", "Right", 21, 21, nullptr},
};
static_assert(std::size(kPravetzKeys) <= std::size(kKeys)); // they share the core's arrays of keys

// The code a Pravetz key sends: `other` is the LAT or KIR key, `lock` its lock, for the letters only.
inline std::uint8_t pravetz_code(const PravetzKey& key, bool pravetz_82, bool other, bool lock, bool control) {
  if (key.cyrillic == nullptr) {
    return other ? key.shifted : key.plain;
  }
  if (control) {
    return key.plain & 0x1F;
  }
  const bool cyrillic = (other || lock) != pravetz_82;
  // The 82's Yu, Sha, Shcha and Che have the codes of @, [, ] and ^, and those signs the codes 32 up.
  const bool swapped = pravetz_82 && (key.plain == '@' || key.plain > 'Z');
  return cyrillic != swapped ? key.shifted : key.plain;
}

inline std::vector<emu::KeyboardRow> pravetz_keyboard_rows(bool pravetz_82) {
  using Place = emu::KeyLegend::Place;
  const auto make = [pravetz_82](std::initializer_list<std::string_view> names, float indent) {
    emu::KeyboardRow row;
    row.indent = indent;
    for (const auto name : names) {
      emu::KeyCap cap;
      cap.control = name == "Reset" ? "Reset" : "Key " + std::string(name);
      const std::string other = pravetz_82 ? "\xD0\x9B\xD0\x90\xD0\xA2" : "\xD0\x9A\xD0\x98\xD0\xA0"; // LAT, KIR
      std::string main(name), top;
      if (name == "Reset") {
        main = "RST";
      } else if (name == "Esc") {
        main = "\xD0\x9E\xD0\xA1\xD0\x92"; // OSV
      } else if (name == "Ctrl") {
        main = "\xD0\x9C\xD0\x9A"; // MK
      } else if (name == "Shift") {
        main = other;
      } else if (name == "Shift Lock") {
        main = other + " \xE2\x86\x93";
      } else if (name == "Repeat") {
        main = "RPT";
      } else if (name == "Return") {
        main = "RETURN";
        cap.width = 1.7f;
      } else if (name == "Delete") {
        main = "DEL";
      } else if (name == "Left") {
        main = "\xE2\x86\x90";
      } else if (name == "Right") {
        main = "\xE2\x86\x92";
      } else if (name == "Down") {
        main = "\xE2\x86\x93";
      } else if (name == "Space") {
        main.clear();
        cap.width = 8;
      } else {
        for (const auto& key : kPravetzKeys) {
          if (key.name == name) {
            main = static_cast<char>(key.plain);
            top = key.cyrillic != nullptr      ? std::string(key.cyrillic)
                  : key.shifted != key.plain ? std::string(1, static_cast<char>(key.shifted))
                                             : std::string();
            if (pravetz_82 && key.cyrillic == nullptr) {
              std::swap(main, top); // the 82's keycaps have the plain sign above
            }
          }
        }
      }
      cap.label = main.empty() ? top : main;
      cap.sticky = name == "Shift" || name == "Ctrl";
      cap.modifier = cap.sticky || name == "Shift Lock" || name == "Esc" || name == "Reset";
      if (!main.empty()) {
        cap.legends.push_back({Place::Main, main});
      }
      if (!top.empty()) {
        cap.legends.push_back({Place::Top, top});
      }
      row.keys.push_back(std::move(cap));
    }
    return row;
  };
  if (pravetz_82) {
    return {make({"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "Colon", "Minus", "Caret", "Reset"}, 0.5f),
            make({"Esc", "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "At", "Repeat", "Return"}, 0.0f),
            make({"Ctrl", "A", "S", "D", "F", "G", "H", "J", "K", "L", "Semicolon", "Left Bracket", "Right Bracket",
                  "Down"},
                 0.4f),
            make({"Shift", "Z", "X", "C", "V", "B", "N", "M", "Comma", "Period", "Slash", "Shift", "Shift Lock"}, 0.9f),
            make({"Space"}, 3.5f)};
  }
  return {make({"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "Colon", "Minus", "Caret", "Reset"}, 0.7f),
          make({"Esc", "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "At", "Backslash", "Return"}, 0.1f),
          make({"Ctrl", "A", "S", "D", "F", "G", "H", "J", "K", "L", "Semicolon", "Left Bracket", "Right Bracket",
                "Shift Lock"},
               0.6f),
          make({"Shift", "Delete", "Z", "X", "C", "V", "B", "N", "M", "Comma", "Period", "Slash", "Shift", "Left",
                "Right"},
               0.0f),
          make({"Space"}, 3.5f)};
}

inline std::string key_name(std::string_view key) { return "Key " + std::string(key); }

inline std::vector<emu::KeyboardRow> keyboard_rows(bool later, bool laser = false) {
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
  if (laser) {
    // (as a photograph of one shows it; the pad's ENTER is on RETURN's line)
    return {make({"Reset", "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "80/40"}),
            make({"Esc", "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "Minus", "Equals", "Delete", "Pad *", "Pad /",
                  "Pause", "Break"}),
            make({"Tab", "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "Left Bracket", "Right Bracket", "Backslash",
                  "Pad 7", "Pad 8", "Pad 9", "Pad -"}),
            make({"Ctrl", "A", "S", "D", "F", "G", "H", "J", "K", "L", "Semicolon", "Quote", "Return", "Pad 4", "Pad 5",
                  "Pad 6", "Pad +"}),
            make({"Shift", "Z", "X", "C", "V", "B", "N", "M", "Comma", "Period", "Slash", "Shift", "Pad 1", "Pad 2",
                  "Pad 3", "Return"}),
            make({"Caps Lock", "Backquote", "Open Apple", "Space", "Closed Apple", "Left", "Right", "Down", "Up",
                  "Pad 0", "Pad ."})};
  }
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
