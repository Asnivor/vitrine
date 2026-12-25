// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <vector>

namespace vitrine::cores::mpf2 {

inline constexpr int kControlLine = 8; // CONTROL has a line of its own, C05F's
inline constexpr int kFireLine = 7;    // where the joystick's button and the full stop are
inline constexpr int kFireBit = 4;

// Eight lines of six contacts, in the machine's rows. RESET isn't in the matrix: the machine adds it to the picture.
[[nodiscard]] const std::vector<MatrixRow>& keyboard_rows(bool tk2000);

} // namespace vitrine::cores::mpf2
