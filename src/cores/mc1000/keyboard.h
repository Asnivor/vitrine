// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <vector>

namespace vitrine::cores::mc1000 {

// SHIFT and CTRL have contacts of their own, outside the eight lines.
inline constexpr int kModifierLine = 8;

// The 50 keys, a word of BASIC over most of the letters. The third legend is that word.
[[nodiscard]] std::vector<MatrixRow> keyboard_rows();

} // namespace vitrine::cores::mc1000
