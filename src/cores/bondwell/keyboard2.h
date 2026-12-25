// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <vector>

namespace vitrine::cores::bondwell {

// The Bondwell 2's keyboard: ten lines of eight contacts, which the program scans.
[[nodiscard]] const std::vector<MatrixRow>& keyboard2_rows();

} // namespace vitrine::cores::bondwell
