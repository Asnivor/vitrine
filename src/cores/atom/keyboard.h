// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <span>
#include <vector>

namespace vitrine::cores::atom {

// A key of the Atom's keyboard: its controller button and where it is, or one of the keys wired
// apart from the matrix.
//
// The matrix: PPI port A's low nibble selects a column (0-9), and port B's bits 0-5 read the six
// rows, active low. CTRL and SHIFT are port B's bits 6 and 7; REPT is port C's bit 6; BREAK resets
// the CPU.
enum KeyCode : int {
  kKeyCtrl = -1,
  kKeyShift = -2,
  kKeyRept = -3,
  kKeyBreak = -4,
};

struct Key {
  const char* control;
  int code;  // 0..: (column << 3) | row; negative: a directly wired key
};

// Every key, in the controller's order.
[[nodiscard]] std::span<const Key> keys();

// The Atom's on-screen keyboard, with its own legends (the shifted characters above the main ones,
// the cursor keys as the arrows moulded on them).
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

} // namespace vitrine::cores::atom
