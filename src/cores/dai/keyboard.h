// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <vector>

namespace vitrine::cores::dai {

// The DAI's 56 keys as they lie: eight lines, one for each output of the TMS5501, of seven contacts.
constexpr int kKeyboardLines = 8;
[[nodiscard]] const std::vector<MatrixRow>& keyboard_rows();

} // namespace vitrine::cores::dai
