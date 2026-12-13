// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <array>
#include <vector>

namespace vitrine::cores::m5 {

// The M5 keyboard's matrix: kMatrix[row][bit] is the control a key presses, or nullptr for an unused bit. The
// computer reads the rows at ports &30-&37 (bits 0-2 select the row, bit 3 is ignored), active high: a pressed
// key sets its bit. The rows are wired so that a scan yields ASCII in order (MAME's m5 input map, which the
// monitor's key routines confirm). Row 7 is the joystick port, not the keyboard, and is handled by the core.
inline constexpr std::array<std::array<const char*, 8>, 7> kMatrix = {{
    {"Key Ctrl", "Key Func", "Key Left Shift", "Key Right Shift", nullptr, nullptr, "Key Space", "Key Return"},
    {"Key 1", "Key 2", "Key 3", "Key 4", "Key 5", "Key 6", "Key 7", "Key 8"},
    {"Key Q", "Key W", "Key E", "Key R", "Key T", "Key Y", "Key U", "Key I"},
    {"Key A", "Key S", "Key D", "Key F", "Key G", "Key H", "Key J", "Key K"},
    {"Key Z", "Key X", "Key C", "Key V", "Key B", "Key N", "Key M", "Key Comma"},
    {"Key 9", "Key 0", "Key Minus", "Key Caret", "Key Period", "Key Slash", "Key Underscore", "Key Backslash"},
    {"Key O", "Key P", "Key At", "Key Left Bracket", "Key L", "Key Semicolon", "Key Colon", "Key Right Bracket"},
}};

// The keyboard as it looks: a compact QWERTY block with the M5's own legends (Func, Ctrl, Shift, the cursor keys
// on @ ; : /), for the on-screen keyboard. The physical arrangement is a best estimate from photographs; the
// matrix it drives is exact (kMatrix).
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

} // namespace vitrine::cores::m5
