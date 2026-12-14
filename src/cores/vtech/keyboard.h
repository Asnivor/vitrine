// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <vector>

namespace vitrine::cores::vtech {

// One key of the VZ-200/VZ-300 keyboard: its controller button, its place in the 8 x 6 matrix (the row is the
// address line the ROM pulls low, the column the data bit it reads), and the legends printed on and around it:
// the key's own character, its shifted symbol, the BASIC keyword above it and the CTRL function below it.
struct Key {
  const char* control;
  int row = 0;
  int column = 0;  // 0-5: data bits D0-D5
  const char* main = "";
  const char* symbol = "";
  const char* keyword = "";
  const char* function = "";
  float width = 1.0f;
  bool modifier = false;
};

// The 45 keys, in the order the ROM scans them (MAME's vtech1 input ports, which the VZ-200 manual's matrix table
// confirms: the "2" key pulls bit 1 low at &68F7).
[[nodiscard]] const std::vector<Key>& keys();

// The keyboard as the real one is laid out, row by row, for the on-screen keyboard: five rows of keys, the wide
// SPACE bar at the bottom, the BASIC keywords above the keys and the functions below them.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

} // namespace vitrine::cores::vtech
