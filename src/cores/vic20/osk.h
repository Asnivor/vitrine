// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <string>
#include <vector>

namespace vitrine::cores::vic20 {

// The VIC-20's keyboard as printed, for the on-screen keyboard: the main block (the shifted symbol at the top of a
// key, the character below; the colour names on the number keys) and the four function keys at the right. Its
// look (ui/theme.rcss, shape "vic20"): the cream case, dark brown keys with white legends, the function keys tan.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

} // namespace vitrine::cores::vic20
