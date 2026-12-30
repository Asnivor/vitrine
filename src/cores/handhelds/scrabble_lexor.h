// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/handhelds/handheld.h"

namespace vitrine::cores::handhelds {

// Scrabble Lexor's case, letters and keys: a line of the grid for each letter, and a line of buttons for each row of nine.
// The clock is the chip's own matter.
[[nodiscard]] Game scrabble_lexor(const char* id, const char* name);

} // namespace vitrine::cores::handhelds
