// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/osborne/keyboard.h"

#include "cores/cpm/key_caps.h"

namespace vitrine::cores::osborne {

// From photographs of the machine. The pad's keys are wired in parallel with the main block's digits, full stop and
// RETURN: the matrix can't tell them apart.
std::vector<emu::KeyboardRow> keyboard_rows() {
  using cpm::gap;
  using cpm::key;
  using cpm::shift;
  std::vector<emu::KeyboardRow> rows(5);
  rows[0].keys = {key("Key Esc", "ESC"),
                  key("Key 1", "1", "!"),
                  key("Key 2", "2", "@"),
                  key("Key 3", "3", "#"),
                  key("Key 4", "4", "$"),
                  key("Key 5", "5", "%"),
                  key("Key 6", "6", "^"),
                  key("Key 7", "7", "&"),
                  key("Key 8", "8", "*"),
                  key("Key 9", "9", "("),
                  key("Key 0", "0", ")"),
                  key("Key Minus", "-", "_"),
                  key("Key Equals", "=", "+"),
                  key("Key Left Bracket", "[", "]"),
                  key("Key Up", cpm::kArrowUp),
                  gap(1.5f),
                  key("Key 7", "7"),
                  key("Key 8", "8"),
                  key("Key 9", "9")};
  rows[1].keys = {key("Key Tab", "TAB", "", 1.5f),
                  key("Key Q", "Q"),
                  key("Key W", "W"),
                  key("Key E", "E"),
                  key("Key R", "R"),
                  key("Key T", "T"),
                  key("Key Y", "Y"),
                  key("Key U", "U"),
                  key("Key I", "I"),
                  key("Key O", "O"),
                  key("Key P", "P"),
                  key("Key Backslash", "\\", "|"),
                  key("Key Apostrophe", "'", "\""),
                  key("Key Left", cpm::kArrowLeft),
                  key("Key Right", cpm::kArrowRight),
                  gap(1.0f),
                  key("Key 4", "4"),
                  key("Key 5", "5"),
                  key("Key 6", "6")};
  rows[2].keys = {shift("Key Ctrl", "CTRL", 1.0f),
                  key("Key Alpha Lock", "ALPHA LOCK"),
                  key("Key A", "A"),
                  key("Key S", "S"),
                  key("Key D", "D"),
                  key("Key F", "F"),
                  key("Key G", "G", "BELL"),
                  key("Key H", "H"),
                  key("Key J", "J"),
                  key("Key K", "K"),
                  key("Key L", "L"),
                  key("Key Semicolon", ";", ":"),
                  key("Key Return", "RETURN", "", 2.0f),
                  key("Key Down", cpm::kArrowDown),
                  gap(1.5f),
                  key("Key 1", "1"),
                  key("Key 2", "2"),
                  key("Key 3", "3")};
  rows[3].indent = 1.0f;
  rows[3].keys = {shift("Key Shift", "SHIFT", 1.5f),
                  key("Key Z", "Z"),
                  key("Key X", "X"),
                  key("Key C", "C"),
                  key("Key V", "V"),
                  key("Key B", "B"),
                  key("Key N", "N"),
                  key("Key M", "M"),
                  key("Key Comma", ",", "<"),
                  key("Key Period", ".", ">"),
                  key("Key Slash", "/", "?"),
                  shift("Key Shift", "SHIFT", 1.5f),
                  gap(2.5f),
                  key("Key 0", "0"),
                  key("Key Period", "."),
                  key("Key Return", "ENTER")};
  rows[4].indent = 3.5f;
  rows[4].keys = {key("Key Space", "", "", 8.0f)};
  for (auto& row : rows) {
    for (auto& cap : row.keys) {
      cap.modifier = false; // every key is the same grey
    }
  }
  return rows;
}

} // namespace vitrine::cores::osborne
