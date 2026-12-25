// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <cstdint>
#include <vector>

namespace vitrine::cores::x07 {

// The lines the sub-processor scans. TKEY gives them to programs as they are.
constexpr std::size_t kLines = 10;
constexpr std::size_t kCursorLine = 0;   // Ins, Del, right, left, up, down, space
constexpr std::size_t kFunctionLine = 5; // F1 to F6
constexpr std::size_t kOtherLine = 8;    // Home, Grph, Num, Off, On/Break
constexpr std::size_t kShiftLine = 9;    // Shift, Ctrl

enum class Shifted : std::uint8_t { Plain, Shift, Ctrl, Num, Graph };

// The character that a key gives, or 0.
[[nodiscard]] std::uint8_t character_of(std::size_t line, int bit, Shifted shifted);
// The key that gives a character by itself.
struct Contact {
  std::size_t line = 0;
  std::uint8_t mask = 0;
};
[[nodiscard]] Contact contact_of(std::uint8_t character);

[[nodiscard]] std::vector<MatrixRow> keyboard_rows();

} // namespace vitrine::cores::x07
