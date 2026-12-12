// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <span>
#include <vector>

namespace vitrine::cores::electron {

// A key of the Electron's keyboard: its controller button and where it is in the matrix: the column is the address
// line (A0-A13) a read of the keyboard's paged ROM pulls low, the row the data bit (D0-D3) the key then pulls high.
// BREAK (column -1) is wired to the reset line, not the matrix.
struct Key {
  const char* control;
  int column;
  int row;
};

// Every key, in the controller's order.
[[nodiscard]] std::span<const Key> keys();

// The on-screen keyboard: the Electron's, with its legends.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

} // namespace vitrine::cores::electron
