// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/jupace/keyboard.h"

#include <algorithm>

namespace vitrine::cores::jupace {

namespace {

using emu::KeyCap;
using emu::KeyLegend;
using emu::KeyboardRow;
using Place = KeyLegend::Place;

// The symbol-shift legends are printed in red on the real keytops; the words above the number keys are
// printed on the case. The style draws both (`ui/theme.rcss`, `.osk.jupace`).
constexpr std::uint32_t kRed = 0xE03030;

// In GRAPHICS mode digit keys 1-7 give character codes 1-7 and key 8 code 0, the block graphics the ROM copies
// into character RAM at boot (read from that RAM: code 1 is the top right quadrant, 2 top left, 3 the top half, 4
// bottom right, 5 the right half, 6 top left and bottom right, 7 all but bottom left; 0 is blank). As
// KeyLegend::graphic: bit 0 top left, 1 top right, 2 bottom left, 3 bottom right; 0x80 a blank block.
constexpr std::uint8_t kGraphics[8] = {0x02, 0x01, 0x03, 0x08, 0x0A, 0x09, 0x0B, 0x80};

KeyCap cap(const Key& key, float width = 1.0f) {
  KeyCap k;
  k.control = std::string("Key ") + key.name;
  k.label = key.main;
  k.alt = key.symbol;
  k.width = width;
  k.sticky = std::string(key.name) == "Shift" || std::string(key.name) == "Symbol Shift";
  k.legends.push_back({Place::Main, key.main});
  if (*key.symbol != 0) {
    k.legends.push_back({Place::TopRight, key.symbol, kRed});
  }
  if (key.name[0] >= '1' && key.name[0] <= '8') {
    k.legends.push_back({Place::Middle, {}, 0, kGraphics[key.name[0] - '1']});
  }
  if (*key.shifted != 0) {
    // the words printed on the case above a key are long ("DELETE LINE", "INVERSE VIDEO"): two lines, as on the
    // machine
    const std::string_view words(key.shifted);
    const auto split = words.rfind(' ');
    if (split == std::string_view::npos) {
      k.legends.push_back({Place::Above, std::string(words)});
    } else {
      // the first line printed is the one further from the key (the renderer numbers the nearest above1)
      k.legends.push_back({Place::Above, std::string(words.substr(split + 1))});
      k.legends.push_back({Place::Above, std::string(words.substr(0, split))});
    }
  }
  return k;
}

} // namespace

// The keys in the order they sit on the machine, row by row from the left; each names its place in the ULA's
// matrix as MAME has it (jupace.cpp's INPUT_PORTS): half-row 0 has SHIFT and SYMBOL SHIFT, 3 the keys 1-5 and 4
// the keys 0 and 9-6.
const std::array<std::array<Key, kKeysPerRow>, kKeyboardRows> kKeyboard = {{
    {{{"1", "1", "!", "DELETE LINE", 3, 0},
      {"2", "2", "@", "CAPS LOCK", 3, 1},
      {"3", "3", "#", "", 3, 2},
      {"4", "4", "$", "INVERSE VIDEO", 3, 3},
      {"5", "5", "%", "←", 3, 4},
      {"6", "6", "&", "↑", 4, 4},
      {"7", "7", "'", "↓", 4, 3},
      {"8", "8", "(", "→", 4, 2},
      {"9", "9", ")", "GRAPHICS", 4, 1},
      {"0", "0", "_", "DELETE", 4, 0}}},
    {{{"Q", "Q", "", "", 2, 0},
      {"W", "W", "", "", 2, 1},
      {"E", "E", "", "", 2, 2},
      {"R", "R", "<", "", 2, 3},
      {"T", "T", ">", "", 2, 4},
      {"Y", "Y", "[", "", 5, 4},
      {"U", "U", "]", "", 5, 3},
      {"I", "I", "©", "", 5, 2},
      {"O", "O", ";", "", 5, 1},
      {"P", "P", "\"", "", 5, 0}}},
    {{{"A", "A", "~", "", 1, 0},
      {"S", "S", "|", "", 1, 1},
      {"D", "D", "\\", "", 1, 2},
      {"F", "F", "{", "", 1, 3},
      {"G", "G", "}", "", 1, 4},
      {"H", "H", "↑", "", 6, 4},
      {"J", "J", "-", "", 6, 3},
      {"K", "K", "+", "", 6, 2},
      {"L", "L", "=", "", 6, 1},
      {"Enter", "ENTER", "", "", 6, 0}}},
    {{{"Shift", "SHIFT", "", "", 0, 0},
      {"Z", "Z", ":", "", 0, 2},
      {"X", "X", "£", "", 0, 3},
      {"C", "C", "?", "", 0, 4},
      {"V", "V", "/", "", 7, 4},
      {"B", "B", "*", "", 7, 3},
      {"N", "N", ",", "", 7, 2},
      {"M", "M", ".", "", 7, 1},
      {"Symbol Shift", "SYMBOL SHIFT", "", "", 0, 1},
      {"Space", "SPACE", "", "", 7, 0}}},
}};

std::vector<const Key*> all_keys() {
  std::vector<const Key*> keys;
  for (const auto& row : kKeyboard) {
    for (const auto& key : row) {
      keys.push_back(&key);
    }
  }
  return keys;
}

std::vector<KeyboardRow> keyboard_layout() {
  std::vector<KeyboardRow> rows;
  rows.reserve(kKeyboardRows);
  for (int r = 0; r < kKeyboardRows; ++r) {
    KeyboardRow row;
    for (int c = 0; c < kKeysPerRow; ++c) {
      const Key& key = kKeyboard[static_cast<std::size_t>(r)][static_cast<std::size_t>(c)];
      // The bottom row is wider than the others on the real machine: SHIFT and SYMBOL SHIFT are wide keys and
      // SPACE is the widest.
      float width = 1.0f;
      if (std::string(key.name) == "Shift") {
        width = 1.5f;
      } else if (std::string(key.name) == "Symbol Shift") {
        width = 1.5f;
      } else if (std::string(key.name) == "Space") {
        width = 2.5f;
      } else if (std::string(key.name) == "Enter") {
        width = 1.8f;
      }
      row.keys.push_back(cap(key, width));
    }
    rows.push_back(std::move(row));
  }
  return rows;
}

std::map<std::string, std::string> default_bindings() {
  std::map<std::string, std::string> bindings;
  for (const Key* key : all_keys()) {
    const std::string name = key->name;
    if (name.size() == 1 && ((name[0] >= 'A' && name[0] <= 'Z') || (name[0] >= '0' && name[0] <= '9'))) {
      bindings["Key " + name] = name;
    }
  }
  bindings["Key Shift"] = "Left Shift, Right Shift";
  bindings["Key Symbol Shift"] = "Left Ctrl, Right Ctrl";
  bindings["Key Enter"] = "Return, Keypad Enter";
  bindings["Key Space"] = "Space";
  return bindings;
}

} // namespace vitrine::cores::jupace
