// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Kevin Thacker, Robbbert
// Derived from: MAME @ db241df3f0 src/mame/exidy/sorcerer.cpp (the keyboard matrix and the keys' names).
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <array>
#include <vector>

namespace vitrine::cores::sorcerer {

// The Sorcerer's keyboard matrix: the monitor writes a line number to port &FE's low four bits and reads the
// line's five keys back in bits 4-0, active low. kMatrix[line][bit] is the control a key presses; bit 4 is
// the leftmost key of the line. Ported from MAME's sorcerer input ports (GPL-2.0-or-later), whose names are
// the keyboard's own legends. Line 12's bit 4 and line 15's bits 4-2 are not connected.
inline constexpr std::array<std::array<const char*, 5>, 16> kMatrix = {{
    {"Key Shift", "Key Shift Lock", "Key Control", "Key Graphic", "Key Stop"},
    {"Key Select", "Key Skip", "Key Space", "Key Repeat", "Key Clear"},
    {"Key 1", "Key Q", "Key A", "Key Z", "Key X"},
    {"Key 2", "Key W", "Key S", "Key D", "Key C"},
    {"Key 3", "Key 4", "Key E", "Key R", "Key F"},
    {"Key 5", "Key T", "Key G", "Key V", "Key B"},
    {"Key 6", "Key Y", "Key H", "Key N", "Key M"},
    {"Key 7", "Key U", "Key J", "Key I", "Key K"},
    {"Key 8", "Key 9", "Key O", "Key L", "Key Comma"},
    {"Key 0", "Key P", "Key Semicolon", "Key Period", "Key Slash"},
    {"Key Colon", "Key Left Bracket", "Key Right Bracket", "Key At", "Key Backslash"},
    {"Key Minus", "Key Caret", "Key Line Feed", "Key Return", "Key Underscore"},
    {nullptr, "Key Pad Minus", "Key Pad Slash", "Key Pad Star", "Key Pad Plus"},
    {"Key Pad 7", "Key Pad 8", "Key Pad 4", "Key Pad 1", "Key Pad 0"},
    {"Key Pad 9", "Key Pad 6", "Key Pad 5", "Key Pad 2", "Key Pad Period"},
    {"Key Pad 3", "Key Pad Equals", nullptr, nullptr, nullptr},
}};

// The keyboard as it looks (the main block, the four control keys above it, and the calculator pad), for the
// on-screen keyboard. Legends are the keys' own: the symbol above the main legend is the shifted one.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

} // namespace vitrine::cores::sorcerer
