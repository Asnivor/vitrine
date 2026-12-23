// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME src/mame/osborne/osborne1.cpp (BSD-3-Clause, copyright-holders Wilbert Pol and Vas Crabb)

#pragma once

#include "emu/services.h"

#include <array>
#include <vector>

namespace vitrine::cores::osborne {

// The keyboard's matrix: kMatrix[line][bit], where line n is read with address bit n set and a key pulls its bit low.
inline constexpr std::array<std::array<const char*, 8>, 8> kMatrix = {{
    {"Key Esc", "Key Tab", "Key Ctrl", nullptr, "Key Shift", "Key Return", "Key Apostrophe", "Key Left Bracket"},
    {"Key 1", "Key 2", "Key 3", "Key 4", "Key 5", "Key 6", "Key 7", "Key 8"},
    {"Key Q", "Key W", "Key E", "Key R", "Key T", "Key Y", "Key U", "Key I"},
    {"Key A", "Key S", "Key D", "Key F", "Key G", "Key H", "Key J", "Key K"},
    {"Key Z", "Key X", "Key C", "Key V", "Key B", "Key N", "Key M", "Key Comma"},
    {"Key Up", "Key Left", "Key 0", "Key Space", "Key Period", "Key P", "Key O", "Key 9"},
    {"Key Right", "Key Down", "Key Minus", "Key Slash", "Key Semicolon", "Key Backslash", "Key L", "Key Equals"},
    {nullptr, nullptr, nullptr, "Key Alpha Lock", nullptr, nullptr, nullptr, nullptr},
}};
inline constexpr std::size_t kLockLine = 7;
inline constexpr std::size_t kLockBit = 3;

// The keyboard as it looks, for the on-screen keyboard.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

} // namespace vitrine::cores::osborne
