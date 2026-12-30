// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// The Videoton TV-Computer's keyboard. The matrix's places are those of the firmware's own tables of ten lines by eight
// bits (at 17BF of the TVC 64's ROM and the Russian one's, 0D28 of the 64+'s), whose last two lines are the sticks. The
// keys' places on the machine are from a photograph of it; the Russian clone's keys sit in the same places with other
// legends.

#include "cores/tvc/keyboard.h"

#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>

namespace vitrine::cores::tvc {

namespace {

// clang-format off
const std::vector<KeyDef> kHungarian{
    {0, 0, "Key 5", "5", "%", 1.0f, false},
    {0, 1, "Key 3", "3", "+", 1.0f, false},
    {0, 2, "Key 2", "2", "\"", 1.0f, false},
    {0, 3, "Key 0", "0", "&", 1.0f, false},
    {0, 4, "Key 6", "6", "/", 1.0f, false},
    {0, 5, "Key I Acute", "Í", "", 1.0f, false},
    {0, 6, "Key 1", "1", "'", 1.0f, false},
    {0, 7, "Key 4", "4", "!", 1.0f, false},
    {1, 0, "Key Caret", "^", "~", 1.0f, false},
    {1, 1, "Key 8", "8", "(", 1.0f, false},
    {1, 2, "Key 9", "9", ")", 1.0f, false},
    {1, 3, "Key U Diaeresis", "Ü", "", 1.0f, false},
    {1, 4, "Key Asterisk", "*", "#", 1.0f, false},
    {1, 5, "Key O Acute", "Ó", "", 1.0f, false},
    {1, 6, "Key O Diaeresis", "Ö", "", 1.0f, false},
    {1, 7, "Key 7", "7", "=", 1.0f, false},
    {2, 0, "Key T", "T", "", 1.0f, false},
    {2, 1, "Key E", "E", "", 1.0f, false},
    {2, 2, "Key W", "W", "", 1.0f, false},
    {2, 3, "Key Semicolon", ";", "$", 1.0f, false},
    {2, 4, "Key Z", "Z", "", 1.0f, false},
    {2, 5, "Key At", "@", "`", 1.0f, false},
    {2, 6, "Key Q", "Q", "", 1.0f, false},
    {2, 7, "Key R", "R", "", 1.0f, false},
    {3, 0, "Key Bracket Right", "]", "}", 1.0f, false},
    {3, 1, "Key I", "I", "", 1.0f, false},
    {3, 2, "Key O", "O", "", 1.0f, false},
    {3, 3, "Key O Double Acute", "Ő", "", 1.0f, false},
    {3, 4, "Key Bracket Left", "[", "{", 1.0f, false},
    {3, 5, "Key U Acute", "Ú", "", 1.0f, false},
    {3, 6, "Key P", "P", "", 1.0f, false},
    {3, 7, "Key U", "U", "", 1.0f, false},
    {4, 0, "Key G", "G", "", 1.0f, false},
    {4, 1, "Key D", "D", "", 1.0f, false},
    {4, 2, "Key S", "S", "", 1.0f, false},
    {4, 3, "Key Backslash", "\\", "|", 1.0f, false},
    {4, 4, "Key H", "H", "", 1.0f, false},
    {4, 5, "Key Less", "<", ">", 1.0f, false},
    {4, 6, "Key A", "A", "", 1.0f, false},
    {4, 7, "Key F", "F", "", 1.0f, false},
    {5, 0, "Key Delete", "DEL", "", 1.0f, true},
    {5, 1, "Key K", "K", "", 1.0f, false},
    {5, 2, "Key L", "L", "", 1.0f, false},
    {5, 3, "Key A Acute", "Á", "", 1.0f, false},
    {5, 4, "Key Return", "RETURN", "", 1.4f, true},
    {5, 5, "Key U Double Acute", "Ű", "", 1.0f, false},
    {5, 6, "Key E Acute", "É", "", 1.0f, false},
    {5, 7, "Key J", "J", "", 1.0f, false},
    {6, 0, "Key B", "B", "", 1.0f, false},
    {6, 1, "Key C", "C", "", 1.0f, false},
    {6, 2, "Key X", "X", "", 1.0f, false},
    {6, 3, "Key Shift", "SHIFT", "", 1.4f, true},
    {6, 4, "Key N", "N", "", 1.0f, false},
    {6, 5, "Key Shift Lock", "LOCK", "", 1.0f, true},
    {6, 6, "Key Y", "Y", "", 1.0f, false},
    {6, 7, "Key V", "V", "", 1.0f, false},
    {7, 0, "Key Alt", "ALT", "", 1.4f, true},
    {7, 1, "Key Comma", ",", "?", 1.0f, false},
    {7, 2, "Key Period", ".", ":", 1.0f, false},
    {7, 3, "Key Escape", "ESC", "", 1.0f, true},
    {7, 4, "Key Control", "CTRL", "", 1.4f, true},
    {7, 5, "Key Space", "SPACE", "", 7.8f, false},
    {7, 6, "Key Minus", "-", "_", 1.0f, false},
    {7, 7, "Key M", "M", "", 1.0f, false},
    {8, 0, "Key Insert", "INS", "", 1.0f, true},
    {8, 1, "Key Up", "↑", "", 1.0f, true},
    {8, 2, "Key Down", "↓", "", 1.0f, true},
    {8, 5, "Key Right", "→", "", 1.0f, true},
    {8, 6, "Key Left", "←", "", 1.0f, true},
};

const std::vector<KeyDef> kRussian{
    {0, 0, "Key 4", "4", "$", 1.0f, false},
    {0, 1, "Key 2", "2", "\"", 1.0f, false},
    {0, 2, "Key 1", "1", "!", 1.0f, false},
    {0, 3, "Key Delete Line", "DL", "", 1.0f, true},
    {0, 4, "Key 5", "5", "%", 1.0f, false},
    {0, 5, "Key Delete Character", "DC", "", 1.0f, true},
    {0, 6, "Key Semicolon", ";", "+", 1.0f, false},
    {0, 7, "Key 3", "3", "#", 1.0f, false},
    {1, 0, "Key Insert Line", "IL", "", 1.0f, true},
    {1, 1, "Key 7", "7", "'", 1.0f, false},
    {1, 2, "Key 8", "8", "(", 1.0f, false},
    {1, 3, "Key 0", "0", "", 1.0f, false},
    {1, 4, "Key Underscore", "_", "", 1.0f, false},
    {1, 5, "Key Minus", "-", "=", 1.0f, false},
    {1, 6, "Key 9", "9", ")", 1.0f, false},
    {1, 7, "Key 6", "6", "&", 1.0f, false},
    {2, 0, "Key E", "E", "", 1.0f, false},
    {2, 1, "Key U", "U", "", 1.0f, false},
    {2, 2, "Key C", "C", "", 1.0f, false},
    {2, 3, "Key Down", "↓", "", 1.0f, true},
    {2, 4, "Key N", "N", "", 1.0f, false},
    {2, 5, "Key Up", "↑", "", 1.0f, true},
    {2, 6, "Key J", "J", "", 1.0f, false},
    {2, 7, "Key K", "K", "", 1.0f, false},
    {3, 0, "Key Insert Character", "IC", "", 1.0f, true},
    {3, 1, "Key Bracket Left", "[", "{", 1.0f, false},
    {3, 2, "Key Bracket Right", "]", "}", 1.0f, false},
    {3, 3, "Key H", "H", "", 1.0f, false},
    {3, 4, "Key Comma", ",", "<", 1.0f, false},
    {3, 5, "Key Colon", ":", "*", 1.0f, false},
    {3, 6, "Key Z", "Z", "", 1.0f, false},
    {3, 7, "Key G", "G", "", 1.0f, false},
    {4, 0, "Key P", "P", "", 1.0f, false},
    {4, 1, "Key W", "W", "", 1.0f, false},
    {4, 2, "Key Y", "Y", "", 1.0f, false},
    {4, 3, "Key Right", "→", "", 1.0f, true},
    {4, 4, "Key R", "R", "", 1.0f, false},
    {4, 5, "Key Left", "←", "", 1.0f, true},
    {4, 6, "Key F", "F", "", 1.0f, false},
    {4, 7, "Key A", "A", "", 1.0f, false},
    {5, 0, "Key Delete", "DEL", "", 1.0f, true},
    {5, 1, "Key L", "L", "", 1.0f, false},
    {5, 2, "Key D", "D", "", 1.0f, false},
    {5, 3, "Key Backslash", "\\", "|", 1.0f, false},
    {5, 4, "Key Return", "RETURN", "", 1.4f, true},
    {5, 5, "Key Period", ".", ">", 1.0f, false},
    {5, 6, "Key V", "V", "", 1.0f, false},
    {5, 7, "Key O", "O", "", 1.0f, false},
    {6, 0, "Key I", "I", "", 1.0f, false},
    {6, 1, "Key S", "S", "", 1.0f, false},
    {6, 2, "Key Caret", "^", "~", 1.0f, false},
    {6, 3, "Key Shift", "SHIFT", "", 1.4f, true},
    {6, 4, "Key T", "T", "", 1.0f, false},
    {6, 5, "Key Shift Lock", "LOCK", "", 1.0f, true},
    {6, 6, "Key Q", "Q", "", 1.0f, false},
    {6, 7, "Key M", "M", "", 1.0f, false},
    {7, 0, "Key Alt", "ALT", "", 1.4f, true},
    {7, 1, "Key B", "B", "", 1.0f, false},
    {7, 2, "Key At", "@", "`", 1.0f, false},
    {7, 3, "Key Escape", "ESC", "", 1.0f, true},
    {7, 4, "Key Control", "CTRL", "", 1.4f, true},
    {7, 5, "Key Space", "SPACE", "", 7.8f, false},
    {7, 6, "Key Slash", "/", "?", 1.0f, false},
    {7, 7, "Key X", "X", "", 1.0f, false},
    {8, 0, "Key Insert", "INS", "", 1.0f, true},
};

// The machine's five rows, as places in the matrix: the line in the upper digit, the bit in the lower.
const std::vector<std::vector<int>> kRows{
    {0x05, 0x03, 0x06, 0x02, 0x01, 0x07, 0x00, 0x04, 0x17, 0x11, 0x12, 0x16, 0x13, 0x15, 0x14, 0x10, 0x80, 0x73},
    {0x25, 0x23, 0x26, 0x22, 0x21, 0x27, 0x20, 0x24, 0x37, 0x31, 0x32, 0x36, 0x33, 0x35, 0x34, 0x30, 0x50},
    {0x45, 0x43, 0x46, 0x42, 0x41, 0x47, 0x40, 0x44, 0x57, 0x51, 0x52, 0x56, 0x53, 0x55, 0x54},
    {0x65, 0x63, 0x66, 0x62, 0x61, 0x67, 0x60, 0x64, 0x77, 0x71, 0x72, 0x76, 0x63},
    {0x74, 0x75, 0x70},
};
// clang-format on

} // namespace

const std::vector<KeyDef>& matrix(bool russian) { return russian ? kRussian : kHungarian; }

std::vector<emu::KeyboardRow> keyboard_rows(bool russian) {
  const auto cap = [&](int row, int bit) {
    emu::KeyCap k;
    for (const auto& key : matrix(russian)) {
      if (key.row == row && key.bit == bit) {
        k.control = key.control;
        k.label = key.legend;
        k.alt = key.alt;
        k.width = key.width;
        k.modifier = key.modifier;
        k.sticky = std::string_view(key.control) == "Key Shift";
      }
    }
    return k;
  };
  static constexpr float kIndent[5] = {0.0f, 0.4f, 0.6f, 0.5f, 2.4f};
  std::vector<emu::KeyboardRow> rows;
  for (std::size_t r = 0; r < kRows.size(); ++r) {
    emu::KeyboardRow row;
    row.indent = kIndent[r];
    for (const int place : kRows[r]) {
      row.keys.push_back(cap(place >> 4, place & 15));
    }
    rows.push_back(std::move(row));
  }
  if (!russian) { // the stick at the keyboard's right
    rows[3].keys.push_back(cap(8, 1));
    for (const int bit : {6, 2, 5}) {
      rows[4].keys.push_back(cap(8, bit));
    }
  }
  return rows;
}

} // namespace vitrine::cores::tvc
