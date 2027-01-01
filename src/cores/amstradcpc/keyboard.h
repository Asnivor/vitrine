// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::cpc {

// The CPC's keyboard as printed, for the on-screen keyboard: the main block, a gap, and the function
// keypad and cursor keys at the right. Its colours by model (the shape, for theme.rcss):
//   "cpc464": charcoal keys, the word keys green, the keypad, ENTER and RETURN blue;
//   "cpc664": light grey keys, the word keys pale blue, the cursor keys blue;
//   "cpc": the 6128's and the Plus range's grey keys, darker grey word keys.
// The 464 and 664 draw the 6128's layout in their colours (their keypads are laid out a little
// differently: the 664's cursor keys sit in a diamond above it).
// The Spanish one has an Ñ for the colon, which is above the semicolon, and a peseta sign for the pound: read from its
// ROM's tables.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows(const std::string& shape = "cpc", bool spanish = false);

// The KC compact's: the CPC's main block in the case of Robotron's A 5105, with f0 to f4 but no f5 to f9.
[[nodiscard]] std::vector<emu::KeyboardRow> kc_compact_keyboard_rows();
[[nodiscard]] bool kc_compact_has_key(std::string_view control);

// The Aleste 520EX's, from its manual's drawings: Russian and Latin in the ЙЦУКЕН order, the function keys above.
[[nodiscard]] std::vector<emu::KeyboardRow> aleste_keyboard_rows();

} // namespace vitrine::cores::cpc
