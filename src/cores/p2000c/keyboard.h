// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <vector>

namespace vitrine::cores::p2000c {

inline constexpr int kKeyColumns = 10;

// The keys of the United Kingdom's model, by the lines X0 to X13 and the columns Y0 to Y9 of the service manual.
[[nodiscard]] std::vector<MatrixRow> keyboard_rows();

} // namespace vitrine::cores::p2000c
