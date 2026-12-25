// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <vector>

namespace vitrine::cores::excalibur64 {

// CAPS LOCK stays down when it is pressed, so the machine keeps its state; this is its contact.
inline constexpr int kCapsLine = 0;
inline constexpr int kCapsContact = 0x20;

[[nodiscard]] std::vector<MatrixRow> keyboard_rows();

} // namespace vitrine::cores::excalibur64
