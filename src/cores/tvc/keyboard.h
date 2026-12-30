// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <vector>

namespace vitrine::cores::tvc {

// One key of the TVC's 10 x 8 keyboard matrix. Port 0x03's low nibble selects the row and port
// 0x58 reads the eight columns, active low.
struct KeyDef {
  int row = 0;
  int bit = 0;
  const char* control = "";
  const char* legend = "";
  const char* alt = "";
  float width = 1.0f;
  bool modifier = false;
};

// The keys and their places in the matrix: the Hungarian machines' or the Russian clone's.
[[nodiscard]] const std::vector<KeyDef>& matrix(bool russian);

// The on-screen keyboard: the same keys where the machine has them.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows(bool russian);

} // namespace vitrine::cores::tvc
