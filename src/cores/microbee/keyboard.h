// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Robbbert
// Derived from: MAME @ db241df3f0
//               src/mame/ausnz/mbee.cpp, mbee.h, mbee_m.cpp, mbee_v.cpp and src/lib/formats/mbee_cas.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <array>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::microbee {

// The Microbee's 8 x 8 keyboard matrix: kMatrix[port][bit] is the control a key presses. The CRTC's
// MA lines scan the matrix: address bits 7-9 select the port, bits 4-6 the bit (MAME's mbee_v.cpp,
// oldkb_matrix_r). The names are the keys' own legends.
inline constexpr std::array<std::array<const char*, 8>, 8> kMatrix = {{
    {"Key At", "Key A", "Key B", "Key C", "Key D", "Key E", "Key F", "Key G"},
    {"Key H", "Key I", "Key J", "Key K", "Key L", "Key M", "Key N", "Key O"},
    {"Key P", "Key Q", "Key R", "Key S", "Key T", "Key U", "Key V", "Key W"},
    {"Key X", "Key Y", "Key Z", "Key Left Bracket", "Key Backslash", "Key Right Bracket", "Key Caret",
     "Key Delete"},
    {"Key 0", "Key 1", "Key 2", "Key 3", "Key 4", "Key 5", "Key 6", "Key 7"},
    {"Key 8", "Key 9", "Key Colon", "Key Semicolon", "Key Comma", "Key Minus", "Key Period", "Key Slash"},
    {"Key Escape", "Key Backspace", "Key Tab", "Key Linefeed", "Key Return", "Key Lock", "Key Break",
     "Key Space"},
    {"Key Up", "Key Ctrl", "Key Down", "Key Left", nullptr, nullptr, "Key Right", "Key Shift"},
}};

// The keyboard in the machine's rows (the top number row with ESC, the QWERTY rows, and the space
// row with its control and cursor keys), for the on-screen keyboard.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

// The PC keyboard bindings for the controls.
[[nodiscard]] std::map<std::string, std::string> default_bindings();

} // namespace vitrine::cores::microbee
