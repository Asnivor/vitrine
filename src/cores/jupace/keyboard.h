// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <array>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::jupace {

// One key of the Ace's 40-key keyboard: what presses it, what is printed on it, and where it sits in the
// ULA's matrix. The matrix is read through port &FE (Users Manual, chapter 23): a row is selected by
// pulling one of the address lines A8-A15 low, and its five keys read as zero on bits 0-4.
struct Key {
  const char* name;     // the control, after "Key ": "A", "Shift", "Enter", "0"
  const char* main;     // the legend on the key
  const char* symbol;   // the symbol-shift legend at the corner of the key, or ""
  const char* shifted;  // the word printed above the key for its shifted function, or ""
  int row;              // the matrix line (port address bit 8 + row)
  int bit;              // the bit of the row's five (of 8) keys
};

// The keyboard as the keys sit on the machine, four rows left to right (Users Manual, chapter 2: SHIFT in
// the bottom left corner, ENTER on the right one row up, SYMBOL SHIFT next to SPACE in the bottom right).
// The top row reads 1 2 3 4 5 0 9 8 7 6, as on the real keyboard.
inline constexpr int kKeyboardRows = 4;
inline constexpr int kKeysPerRow = 10;
extern const std::array<std::array<Key, kKeysPerRow>, kKeyboardRows> kKeyboard;

// Every key, row by row.
[[nodiscard]] std::vector<const Key*> all_keys();

// The keys as rows for the on-screen keyboard, with the machine's own legends.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_layout();

// The PC keyboard bindings: the letters and digits, SHIFT and SYMBOL SHIFT as sticky shifts, ENTER, SPACE and
// the punctuation the Ace prints on its keys.
[[nodiscard]] std::map<std::string, std::string> default_bindings();

} // namespace vitrine::cores::jupace
