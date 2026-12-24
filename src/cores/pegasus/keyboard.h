// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <vector>

namespace vitrine::cores::pegasus {

[[nodiscard]] const std::vector<MatrixRow>& keyboard_rows();

} // namespace vitrine::cores::pegasus
