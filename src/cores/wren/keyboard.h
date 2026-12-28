// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <vector>

namespace vitrine::cores::wren {

// Beside the 8279's eight rows: its own inputs for these two keys.
inline constexpr int kShiftLine = 8;
inline constexpr int kControlLine = 9;

[[nodiscard]] std::vector<MatrixRow> keyboard_rows();

} // namespace vitrine::cores::wren
