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
  bool sticky = false;
};

// The matrix, from the translation tables in the main ROM at &D7BF-&D8FE (unshifted, shifted,
// control and alternate tables), with the Hungarian accented keys as their own keys.
[[nodiscard]] const std::vector<KeyDef>& matrix();

// The on-screen keyboard: the same keys, arranged in the physical rows of the machine's keyboard.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

} // namespace vitrine::cores::tvc
