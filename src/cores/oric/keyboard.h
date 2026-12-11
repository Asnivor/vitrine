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
  const char* control;
  int code;
  bool atmos_only = false;  // FUNCT
};

// Every key, in the controller's order.
[[nodiscard]] std::span<const Key> keys();

// The on-screen keyboard: "oric1" (the Oric-1's) or "atmos" (the Atmos's, with FUNCT).
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows(const std::string& shape);

} // namespace vitrine::cores::oric
