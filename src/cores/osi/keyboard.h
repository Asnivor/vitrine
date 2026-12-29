// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/osi/osi.cpp (the 8 x 8 keyboard matrix and key legends of the OSI machines)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/osi/firmware.h"
#include "emu/core.h"

#include <array>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::osi {

// One key of the 8 x 8 matrix: MAME's active-low rows, the hardware's own legends.
struct MatrixKey {
  const char* name;  // controller button name, e.g. "Key P"
  const char* label; // the main legend
  const char* alt;   // the shifted legend, or empty
  int row = 0;
  int bit = 0;
  bool modifier = false;   // drawn in the keyboard's second colour
  bool sticky = false;     // a shift held while another key is pressed
  bool shift_lock = false; // the locking SHIFT LOCK key
  const char* binding = "";
};

inline constexpr std::size_t kKeyCount = 52;

[[nodiscard]] std::span<const MatrixKey> matrix_keys();
[[nodiscard]] const MatrixKey* find_key(std::string_view name);
[[nodiscard]] const char* line_feed_key_name(Model model);
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows(Model model);
[[nodiscard]] std::map<std::string, std::string> default_bindings();

} // namespace vitrine::cores::osi
