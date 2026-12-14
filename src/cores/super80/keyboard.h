// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::super80 {

// One key of the Super-80's 8 x 8 keyboard matrix (the Z80 PIO's port B bits, with port A's low bits selecting
// the row): the control it presses, its legend and where it sits in the matrix. The wiring is MAME's super80.cpp
// input ports (KEY.0-7); the physical layout is the machine's typewriter-style keyboard.
struct MatrixKey {
  const char* control;
  const char* main;
  const char* alt;
  std::uint8_t row;
  std::uint8_t bit;
};

[[nodiscard]] std::span<const MatrixKey> matrix_keys();
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

} // namespace vitrine::cores::super80
