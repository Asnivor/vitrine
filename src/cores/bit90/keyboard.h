// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <vector>

namespace vitrine::cores::bit90 {

// The 66 keys. The third legend is the word the key gives with BASIC held.
[[nodiscard]] std::vector<MatrixRow> keyboard_rows();

} // namespace vitrine::cores::bit90
