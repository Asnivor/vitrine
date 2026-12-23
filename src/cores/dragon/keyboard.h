// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::dragon {

// A key of the Dragon's keyboard: its control's name and where it sits in the matrix, as a Dragon wires it
// (row: the PIA0 port A input, PA0-PA6; column: the port B output, PB0-PB7). The Tandy Color Computer has the
// same keys on rows rotated by two (coco_row).
struct Key {
  const char* control;  // "Key A", "Key ENTER"
  int row, column;
};

[[nodiscard]] std::span<const Key> keys();
// The CoCo 3's four extra keys, after the CoCo 1/2's: its row 6's unused crosspoints (MAME's coco3 key matrix).
[[nodiscard]] std::span<const Key> coco3_keys();
// The CoCo's row for a key at a Dragon's row: rows 0-5 move down two (wrapping), row 6 stays.
[[nodiscard]] inline int coco_row(int dragon_row) { return dragon_row == 6 ? 6 : (dragon_row + 4) % 6; }

// The CP 400 Color II's: Ctrl, PA1, PA2 and PA3 at the same crosspoints (MAME's cp400c2 key matrix).
[[nodiscard]] std::span<const Key> cp400ii_keys();

// The keyboard as it looks, for the on-screen keyboard.
enum class KeyboardLook : int {
  Dragon,   // the Dragon 32's and 64's, and the CoCo's (the same keys)
  CoCo3,    // with its Ctrl, Alt, F1 and F2 on the bottom row
  Spanish,  // the Dragon 200-E's
  CP400II,  // with Ctrl and PA1 to PA3
};
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows(KeyboardLook look = KeyboardLook::Dragon);

// The keys held, as the matrix's columns: bit r clear in column[c] when the key at (r, c) is down; and as rows.
struct Matrix {
  std::uint8_t column[8];
  std::uint8_t row[7];
};

// XRoar's keyboard_read_matrix: what the PIA0 ports see through the matrix, with ghosting (keys sharing a row
// or column join their lines), given what each side drives. Rows are port A (sinks only), columns port B.
struct MatrixState {
  std::uint8_t row_source, row_sink, col_source, col_sink;
};
void read_matrix(const Matrix& m, MatrixState& s);

} // namespace vitrine::cores::dragon
