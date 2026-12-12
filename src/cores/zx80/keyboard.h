// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

namespace vitrine::cores::zx80 {

// The 40-key matrix in its eight half-rows. A row is selected by the high address byte of a read from
// port &FE (A8-A15 low), and its five keys appear on bits 0-4 (low while pressed). Names as the
// Spectrum core's.
inline constexpr std::array<std::string_view, 40> kMatrix = {
    "Key Shift", "Key Z",   "Key X", "Key C",  "Key V",   // row 0 (A8)
    "Key A",     "Key S",   "Key D", "Key F",  "Key G",   // row 1 (A9)
    "Key Q",     "Key W",   "Key E", "Key R",  "Key T",   // row 2 (A10)
    "Key 1",     "Key 2",   "Key 3", "Key 4",  "Key 5",   // row 3 (A11)
    "Key 0",     "Key 9",   "Key 8", "Key 7",  "Key 6",   // row 4 (A12)
    "Key P",     "Key O",   "Key I", "Key U",  "Key Y",   // row 5 (A13)
    "Key NewLine", "Key L", "Key K", "Key J",  "Key H",   // row 6 (A14)
    "Key Space", "Key Period", "Key M", "Key N", "Key B", // row 7 (A15)
};

// The on-screen keyboard: the ZX80's keys with the legends printed on its case (the keyword each key
// enters in K mode above it, its character on it, and the shifted symbol beside it).
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

} // namespace vitrine::cores::zx80
