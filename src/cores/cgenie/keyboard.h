// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::cgenie {

// One key of the Colour Genie's keyboard matrix. The ROM puts a row's select bit in the address
// (&F800-&F8FF, one bit a row) and reads the columns: a pressed key reads 1 (MAME's active-high
// matrix).
struct Key {
  const char* control; // the controller button
  std::uint8_t row;    // the address bit that selects the row
  std::uint8_t bit;    // the bit it sets in the row's byte
};

// Every key of the 58-key keyboard: the letters alphabetically, the digits and symbols, RETURN,
// SHIFT, CTRL, BREAK, CLEAR, the four arrows, MOD SEL, RPT and F1-F4.
[[nodiscard]] std::span<const Key> keys();

// The on-screen keyboard as the machine's rows, with the machine's own legends (RETURN, CLEAR,
// BREAK, MOD SEL, RPT, the arrows).
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

} // namespace vitrine::cores::cgenie
