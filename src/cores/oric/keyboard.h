// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::oric {

// A key of the Oric's keyboard: its controller button and where it is in the matrix, (row << 3) | column:
// the row is the VIA's PB0-PB2 (through a 4028 decoder), the column a bit of the AY's port A (low selects
// it), and a pressed key in a selected column of the selected row raises PB3.
struct Key {
  enum class Only : int { All, Atmos, Pravetz };
  const char* control;
  int code;
  Only only = Only::All;  // FUNCT is the Atmos's; C/L and ^ the Pravetz 8D's
};

// Every key, in the controller's order.
[[nodiscard]] std::span<const Key> keys();

// The on-screen keyboard: "oric1" (the Oric-1's), "atmos" (the Atmos's, with FUNCT) or "pravetz" (the Pravetz 8D's,
// its Cyrillic legends and its C/L and ^ keys).
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows(const std::string& shape);

} // namespace vitrine::cores::oric
