// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <vector>

namespace vitrine::cores::c65 {

// The Commodore 65's 77 keys in their rows: the thirteen small ones along the top, and the C64's below them with the
// cursor keys as a cross's lower half at the right. The shape is "c65" (theme.rcss).
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

} // namespace vitrine::cores::c65
