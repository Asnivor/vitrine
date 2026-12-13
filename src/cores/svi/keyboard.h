// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <array>
#include <vector>

namespace vitrine::cores::svi {

// The SVI-318/328 keyboard matrix: 16 rows of eight keys, the PPI's port C (bits 0-3) selecting the row and its
// port B reading the row's keys (active low). Rows 9 and 10 are the SVI-328's numeric keypad; the SVI-318's rubber
// keyboard has none, so they read as released. The wiring is MAME's svi318.cpp (its KEY.0 to KEY.15 input ports);
// the legends are the machine's own (the SVI-328 user manual, the keyboard chapter).
inline constexpr std::array<std::array<const char*, 8>, 11> kMatrix = {{
    {"Key 0", "Key 1", "Key 2", "Key 3", "Key 4", "Key 5", "Key 6", "Key 7"},
    {"Key 8", "Key 9", "Key Colon", "Key Quote", "Key Comma", "Key Equals", "Key Period", "Key Slash"},
    {"Key Minus", "Key A", "Key B", "Key C", "Key D", "Key E", "Key F", "Key G"},
    {"Key H", "Key I", "Key J", "Key K", "Key L", "Key M", "Key N", "Key O"},
    {"Key P", "Key Q", "Key R", "Key S", "Key T", "Key U", "Key V", "Key W"},
    {"Key X", "Key Y", "Key Z", "Key Left Bracket", "Key Backslash", "Key Right Bracket", "Key Backspace",
     "Key Up"},
    {"Key Shift", "Key Ctrl", "Key Graph", "Key Code", "Key Esc", "Key Stop", "Key Return", "Key Left"},
    {"Key F1", "Key F2", "Key F3", "Key F4", "Key F5", "Key Home", "Key Ins", "Key Down"},
    {"Key Space", "Key Tab", "Key Del", "Key Caps", "Key Select", "Key Print", "Key Unused", "Key Right"},
    {"Key Pad 0", "Key Pad 1", "Key Pad 2", "Key Pad 3", "Key Pad 4", "Key Pad 5", "Key Pad 6", "Key Pad 7"},
    {"Key Pad 8", "Key Pad 9", "Key Pad +", "Key Pad -", "Key Pad *", "Key Pad /", "Key Pad Enter", "Key Pad ,"},
}};

// Which keys the machine has: the SVI-318's rubber keyboard (rows 0-8) or the SVI-328's full-travel one with its
// numeric keypad (all rows). The SVI-318's cursor keys double as its built-in joystick; they are the same keys.
enum class Layout { Svi318, Svi328 };

// The keyboard as it looks, for the on-screen keyboard.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows(Layout layout);

} // namespace vitrine::cores::svi
