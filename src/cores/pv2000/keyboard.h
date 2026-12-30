// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Wilbert Pol
// Derived from: MAME @ db241df3f0 src/mame/casio/pv2000.cpp (the keyboard matrix input ports)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <array>
#include <vector>

namespace vitrine::cores::pv2000 {

// The PV-2000's keyboard matrix (MAME's input ports, confirmed against the BIOS's scan at &0166 and its
// translation tables at &028B): kMatrix[column][bit] is the control a key presses, active high. A column is
// selected by writing it to port &20; its bits 4-7 are read from port &10 and bits 0-3 from port &20. The
// matrix also carries the game controls: the eight cursor keys (STICK(0), with the four diagonals in column
// 5), STICK(1)'s four directions in columns 6 and 7 bits 2-3, and the four attack bits in column 8 bits 0-3.
// Column 9 has only the STOP key (bit 3). nullptr is an unconnected bit.
inline constexpr std::array<std::array<const char*, 8>, 10> kMatrix = {{
    {"Key 4", "Key 3", "Key 2", "Key 1", "Key 8", "Key 7", "Key 6", "Key 5"},
    {"Key R", "Key E", "Key W", "Key Q", "Key I", "Key U", "Key Y", "Key T"},
    {"Key F", "Key D", "Key S", "Key A", "Key K", "Key J", "Key H", "Key G"},
    {"Key C", "Key X", "Key Z", "Key Hiragana", "Key Space", "Key N", "Key B", "Key V"},
    {"Key Yen", "Key IN4_1", "Key IN4_2", "Key Home", "Key 9", "Key Minus", "Key Caret", "Key 0"},
    {"Key CRSR Up+Left", "Key CRSR Down+Left", "Key CRSR Down+Right", "Key CRSR Up+Right",
     "Key O", "Key At", "Key Left Bracket", "Key P"},
    {"Key CRSR Down", "Key CRSR Right", "P1 Down", "P1 Right",
     "Key L", "Key Colon", "Key Right Bracket", "Key Semicolon"},
    {"Key CRSR Left", "Key CRSR Up", "P1 Left", "P1 Up",
     "Key M", "Key Period", "Key Slash", "Key Comma"},
    {"Attack 0", "Attack 1", "Attack 2", "Attack 3", "Key Return", "Key Mode", "Key Del", "Key IN8_7"},
    {nullptr, nullptr, nullptr, "Key Stop", nullptr, nullptr, nullptr, nullptr},
}};

// The modifier port &40: bit 0 Color, bit 1 Func, bit 2 Shift (active high).
inline constexpr std::array<const char*, 3> kModifiers = {{"Key Color", "Key Func", "Key Shift"}};

// The keyboard as it looks: the standard Japanese layout's rows with the machine's own legends and the
// keys' placed controls, for the on-screen keyboard.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

} // namespace vitrine::cores::pv2000
