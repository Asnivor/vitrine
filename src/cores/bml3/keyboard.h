// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <vector>

namespace vitrine::cores::bml3 {

// The keys, by the number the keyboard's counter has as it passes each: a line of the table is 32 of them. BREAK has a
// wire of its own.
[[nodiscard]] const std::vector<MatrixRow>& keyboard_rows();

inline constexpr const char* kBreakKey = "Key Break";

} // namespace vitrine::cores::bml3
