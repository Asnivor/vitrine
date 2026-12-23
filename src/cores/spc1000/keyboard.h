// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <vector>

namespace vitrine::cores::spc1000 {

// The SPC-1000's 69 keys: ten lines of eight contacts.
[[nodiscard]] std::vector<MatrixRow> keyboard_rows();

} // namespace vitrine::cores::spc1000
