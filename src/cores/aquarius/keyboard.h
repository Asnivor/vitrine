// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders: Nathan Woods, Nigel Barnes
// Derived from: MAME @ db241df3f0 src/mame/mattel/aquarius.cpp (the INPUT_PORTS keyboard matrix)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <array>
#include <vector>

namespace vitrine::cores::aquarius {

// The Aquarius's 8 x 6 keyboard matrix, from MAME's aquarius.cpp (the INPUT_PORTS): kMatrix[row][bit] is the
// control a key presses. A read of port &FF starts at &FF and ANDs each row whose select line (the high half of
// the port address, A8-A15) is low. The rows are the electrical ones, not the keyboard's: the physical rows are in
// keyboard_rows().
inline constexpr std::array<std::array<const char*, 6>, 8> kMatrix = {{
    {"Key Equals", "Key Backspace", "Key Colon", "Key Return", "Key Semicolon", "Key Period"},
    {"Key Minus", "Key Slash", "Key 0", "Key P", "Key L", "Key Comma"},
    {"Key 9", "Key O", "Key K", "Key M", "Key N", "Key J"},
    {"Key 8", "Key I", "Key 7", "Key U", "Key H", "Key B"},
    {"Key 6", "Key Y", "Key G", "Key V", "Key C", "Key F"},
    {"Key 5", "Key T", "Key 4", "Key R", "Key D", "Key X"},
    {"Key 3", "Key E", "Key S", "Key Z", "Key Space", "Key A"},
    {"Key 2", "Key W", "Key 1", "Key Q", "Key Shift", "Key Ctrl"},
}};

// The keyboard as rows of keys, key for key and left to right as they sit on the machine (the manual's picture):
// RST and the number row, CTL and QWERTY, SHIFT and ASDF, SPACE and ZXCV. Each key carries the legends printed
// on it and the BASIC keyword its overlay prints above it for CTL.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

} // namespace vitrine::cores::aquarius
