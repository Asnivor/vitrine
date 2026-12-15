// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <vector>

namespace vitrine::cores::cbm2 {

// The CBM-II keyboard as printed, for the on-screen keyboard: the function row, the typing block, the
// cursor cluster and the numeric keypad. Its look is ui/theme.rcss's `.osk.cbm2`.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

} // namespace vitrine::cores::cbm2
