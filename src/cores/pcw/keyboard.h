// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <array>
#include <vector>

namespace vitrine::cores::pcw {

// The PCW keyboard's matrix as its 8048 scans it: kMatrix[line][bit] is the control a key presses on scan line 0-11
// (P1 and P2's top bits), bit 0 the BUS's low bit. The controller sends line n to &3FF0 + n of block 3, except that
// it swaps the low seven bits of lines 9 and 10 (its code at &0BC), so &3FF9 holds DEL<- alone and &3FFA the rest of
// line 9 with ALT: as PCW programs read them (Distractions' table) and as CP/M numbers its keys. The lines and bits
// are MAME's pcw.cpp input map; the legends are the UK keyboard's, as CP/M Plus's own key table gives them (the keys
// it types, shifted and with EXTRA: the cursor pad's keys type the digits with EXTRA, so they are named by those).
inline constexpr std::array<std::array<const char*, 8>, 11> kMatrix = {{
    {"Key f3/f4", "Key Pad 0", "Key f1/f2", "Key Paste", "Key Pad 9", "Key Pad 6", "Key Pad 3", "Key Pad 2"},
    {"Key Exit", "Key Ptr", "Key Cut", "Key Copy", "Key Pad 8", "Key Pad 4", "Key Pad 5", "Key Pad 1"},
    {"Key Del Right", "Key Right Bracket", "Key Return", "Key Hash", "Key Pad 7", "Key Shift", "Key Half",
     "Key Plus Box"},
    {"Key Equals", "Key Minus", "Key Left Bracket", "Key P", "Key Section", "Key Semicolon", "Key Slash",
     "Key Period"},
    {"Key 0", "Key 9", "Key O", "Key I", "Key L", "Key K", "Key M", "Key Comma"},
    {"Key 8", "Key 7", "Key U", "Key Y", "Key H", "Key J", "Key N", "Key Space"},
    {"Key 6", "Key 5", "Key R", "Key T", "Key G", "Key F", "Key B", "Key V"},
    {"Key 4", "Key 3", "Key E", "Key W", "Key S", "Key D", "Key C", "Key X"},
    {"Key 1", "Key 2", "Key Stop", "Key Q", "Key Tab", "Key A", "Key Shift Lock", "Key Z"},
    {"Key f5/f6", "Key Extra", "Key Can", "Key Minus Box", "Key f7/f8", "Key Enter", "Key Pad Period",
     "Key Del Left"},
    {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, "Key Alt"},
}};

// The keyboard as it looks, for the on-screen keyboard (the 8256's layout).
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

} // namespace vitrine::cores::pcw
