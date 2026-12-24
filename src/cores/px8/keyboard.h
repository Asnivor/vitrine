// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <vector>

namespace vitrine::cores::px8 {

// The PX-8's keys in their places, with the legends of the American machine: nine lines of eight contacts.
[[nodiscard]] std::vector<MatrixRow> keyboard_rows();

} // namespace vitrine::cores::px8
