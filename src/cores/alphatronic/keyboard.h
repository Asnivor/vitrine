// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::alphatronic {

// The 87 keys: twelve lines of eight. The German keyboard has the same places with other legends.
[[nodiscard]] const std::vector<MatrixRow>& keyboard_rows(bool german);

// The controls of both.
[[nodiscard]] std::map<std::string, std::string> keyboard_bindings();

} // namespace vitrine::cores::alphatronic
