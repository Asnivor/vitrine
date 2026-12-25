// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <array>
#include <vector>

namespace vitrine::cores::einstein {

// The Einstein's keyboard matrix: eight lines of eight bits. Writing a line number to the AY's port A (register 14)
// selects the lines whose bit is low; reading the AY's port B (register 15) gives their keys, active low.
// kMatrix[line][bit] is the control a key presses. After MAME's einstein input map (Ports LINE0-LINE7). An empty
// name is a bit the real keyboard doesn't use. The graph, control and shift keys are not in the matrix: they are
// read in port &20's bits 5-7.
inline constexpr std::array<std::array<const char*, 8>, 8> kMatrix = {{
    {"Key Break", nullptr, "Key F0", "Key F7", "Key Caps Lock", "Key Enter", "Key Space", "Key Esc"},
    {"Key I", "Key O", "Key P", "Key Left", "Key Minus", "Key Down", "Key Backslash", "Key 0"},
    {"Key K", "Key L", "Key Semicolon", "Key Colon", "Key Right", "Key Tab", "Key 9", "Key F5"},
    {"Key Comma", "Key Period", "Key Slash", "Key 8", "Key Delete", "Key Equals", "Key Up", "Key F4"},
    {"Key 7", "Key 6", "Key 5", "Key 4", "Key 3", "Key 2", "Key 1", "Key F3"},
    {"Key U", "Key Y", "Key T", "Key R", "Key E", "Key W", "Key Q", "Key F2"},
    {"Key J", "Key H", "Key G", "Key F", "Key D", "Key S", "Key A", "Key F1"},
    {"Key M", "Key N", "Key B", "Key V", "Key C", "Key X", "Key Z", "Key F6"},
}};

// The keyboard as it looks, for the on-screen keyboard: the main block, the function keys F0-F7, the
// graph/control/shift keys and the cursor keys.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows(bool einstein256 = false);

} // namespace vitrine::cores::einstein
