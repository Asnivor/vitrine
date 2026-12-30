// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <vector>

namespace vitrine::cores::fp1100 {

// The keyboard: lines 1 to 12, and on each the contact of bit 7 is a key that interrupts.
[[nodiscard]] std::vector<MatrixRow> keyboard_rows();
// The same with the legends of the Spanish FP-1000 whose ROMs exist.
[[nodiscard]] std::vector<MatrixRow> spanish_rows();

} // namespace vitrine::cores::fp1100
