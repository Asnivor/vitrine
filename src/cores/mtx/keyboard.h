// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <array>
#include <vector>

namespace vitrine::cores::mtx {

// The MTX keyboard's 8 x 10 matrix: kMatrix[row][column] is the control a key presses (port 5 selects the
// rows, active low; port 5 reads columns 0-7 and port 6 columns 8-9). The names are the keys' own legends.
// After MAME's mtx512 input map and MEMU's kbd2.c (both checked against the MTX keyboard photograph).
inline constexpr std::array<std::array<const char*, 10>, 8> kMatrix = {{
    {"Key 1", "Key 3", "Key 5", "Key 7", "Key 9", "Key Minus", "Key Backslash", "Key Page", "Key BRK", "Key F1"},
    {"Key ESC", "Key 2", "Key 4", "Key 6", "Key 8", "Key 0", "Key Caret", "Key EOL", "Key BS", "Key F5"},
    {"Key CTRL", "Key W", "Key R", "Key Y", "Key I", "Key P", "Key Left Bracket", "Key Up", "Key TAB", "Key F2"},
    {"Key Q", "Key E", "Key T", "Key U", "Key O", "Key At", "Key Line Feed", "Key Left", "Key DEL", "Key F6"},
    {"Key Alpha Lock", "Key S", "Key F", "Key H", "Key K", "Key Semicolon", "Key Right Bracket", "Key Right", nullptr,
     "Key F7"},
    {"Key A", "Key D", "Key G", "Key J", "Key L", "Key Colon", "Key RET", "Key Home", nullptr, "Key F3"},
    {"Key Left Shift", "Key X", "Key V", "Key N", "Key Comma", "Key Slash", "Key Right Shift", "Key Down", nullptr,
     "Key F8"},
    {"Key Z", "Key C", "Key B", "Key M", "Key Period", "Key Underscore", "Key INS", "Key CLS", "Key Space", "Key F4"},
}};

// The keyboard as it looks (Memotech's layout: the main block, the twelve-key editing pad with its digits, and
// the eight function keys), for the on-screen keyboard. The two blank keys either side of the space bar are
// the reset keys, pressed together.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

} // namespace vitrine::cores::mtx
