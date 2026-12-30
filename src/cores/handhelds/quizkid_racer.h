// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/handhelds/handheld.h"

namespace vitrine::cores::handhelds {

// The case, the display and the keys of National's QuizKid Racer, which came with an MM5799 and later with a COP420.
// Digit n is grid n, and the green light segment 8 of grid 8. A line of keys has the first in bit 0.
void add_quizkid_racer(Game& game);

} // namespace vitrine::cores::handhelds
