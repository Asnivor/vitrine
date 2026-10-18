// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <string>
#include <vector>

namespace vitrine::cores::c64 {

// The C64's keyboard as printed, for the on-screen keyboard: the main block (the shifted symbol at the
// top of a key, the character below; the colour names at the top right of the number keys) and the four
// function keys at the right. Its look by shape (theme.rcss):
//   "c64": the breadbin's dark brown keys with cream legends, the function keys tan;
//   "c64c": the C64C's off-white keys with dark legends, the function keys grey.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

} // namespace vitrine::cores::c64
