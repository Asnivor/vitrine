// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <vector>

namespace vitrine::cores::cpc {

// The CPC's keyboard as printed, for the on-screen keyboard: the main block, a gap, and the function
// keypad and cursor keys at the right. Shape "cpc".
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

} // namespace vitrine::cores::cpc
