// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <vector>

namespace vitrine::cores::ti998 {

// The TI-99/8's 54 keys. A line is a column that the TMS9901 selects; a bit is one of its inputs from interrupt 6 on.
const std::vector<MatrixRow>& keyboard_rows();

} // namespace vitrine::cores::ti998
