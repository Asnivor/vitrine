// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace vitrine::cores::cbm2 {

// The CBM-II keyboard matrix: TPI2's port A and port B drive the 16 row lines low (PA0-PA7, PB0-PB7);
// its port C bits 0-5 read the six column lines. The names follow MAME's cbm2 input ports (derived from
// MAME src/mame/commodore/cbm2.cpp, BSD-3-Clause): the keys' controls and the matrix cell each sits in.
// Rows 0-7 are PA0-PA7, rows 8-15 are PB0-PB7.
struct MatrixKey {
  const char* control;
  std::uint8_t row;
  std::uint8_t bit;
};

inline constexpr std::uint8_t kRows = 16;
inline constexpr std::uint8_t kColumns = 6;

// Every key that has its own matrix cell. Both SHIFT keys share PB0 bit 4, as on the machine.
inline constexpr std::array<MatrixKey, 93> kKeys{{
    // PA0
    {"Key F9", 0, 0}, {"Key 9", 0, 1}, {"Key O", 0, 2}, {"Key L", 0, 3}, {"Key Semicolon", 0, 4},
    {"Key Slash", 0, 5},
    // PA1
    {"Key F10", 1, 0}, {"Key 0", 1, 1}, {"Key Minus", 1, 2}, {"Key P", 1, 3}, {"Key Left Bracket", 1, 4},
    {"Key Apostrophe", 1, 5},
    // PA2
    {"Key Down Arrow", 2, 0}, {"Key Equals", 2, 1}, {"Key Pound", 2, 2}, {"Key Right Bracket", 2, 3},
    {"Key Return", 2, 4}, {"Key Pi", 2, 5},
    // PA3
    {"Key Up Arrow", 3, 0}, {"Key Left Arrow", 3, 1}, {"Key Right Arrow", 3, 2}, {"Key INS/DEL", 3, 3},
    {"Key C=", 3, 4},
    // PA4
    {"Key CLR/HOME", 4, 0}, {"Key KP ?", 4, 1}, {"Key KP 7", 4, 2}, {"Key KP 4", 4, 3}, {"Key KP 1", 4, 4},
    {"Key KP 0", 4, 5},
    // PA5
    {"Key OFF/RVS", 5, 0}, {"Key KP CE", 5, 1}, {"Key KP 8", 5, 2}, {"Key KP 5", 5, 3}, {"Key KP 2", 5, 4},
    {"Key KP .", 5, 5},
    // PA6
    {"Key NORM/GRAPH", 6, 0}, {"Key KP *", 6, 1}, {"Key KP 9", 6, 2}, {"Key KP 6", 6, 3}, {"Key KP 3", 6, 4},
    {"Key KP 00", 6, 5},
    // PA7
    {"Key RUN/STOP", 7, 0}, {"Key KP /", 7, 1}, {"Key KP -", 7, 2}, {"Key KP +", 7, 3}, {"Key KP Enter", 7, 4},
    // PB0
    {"Key F1", 8, 0}, {"Key Esc", 8, 1}, {"Key Tab", 8, 2}, {"Key Left Shift", 8, 4}, {"Key Right Shift", 8, 4},
    {"Key Ctrl", 8, 5},
    // PB1
    {"Key F2", 9, 0}, {"Key 1", 9, 1}, {"Key Q", 9, 2}, {"Key A", 9, 3}, {"Key Z", 9, 4},
    // PB2
    {"Key F3", 10, 0}, {"Key 2", 10, 1}, {"Key W", 10, 2}, {"Key S", 10, 3}, {"Key X", 10, 4}, {"Key C", 10, 5},
    // PB3
    {"Key F4", 11, 0}, {"Key 3", 11, 1}, {"Key E", 11, 2}, {"Key D", 11, 3}, {"Key F", 11, 4}, {"Key V", 11, 5},
    // PB4
    {"Key F5", 12, 0}, {"Key 4", 12, 1}, {"Key R", 12, 2}, {"Key T", 12, 3}, {"Key G", 12, 4}, {"Key B", 12, 5},
    // PB5
    {"Key F6", 13, 0}, {"Key 5", 13, 1}, {"Key 6", 13, 2}, {"Key Y", 13, 3}, {"Key H", 13, 4}, {"Key N", 13, 5},
    // PB6
    {"Key F7", 14, 0}, {"Key 7", 14, 1}, {"Key U", 14, 2}, {"Key J", 14, 3}, {"Key M", 14, 4}, {"Key Space", 14, 5},
    // PB7
    {"Key F8", 15, 0}, {"Key 8", 15, 1}, {"Key I", 15, 2}, {"Key K", 15, 3}, {"Key Comma", 15, 4},
    {"Key Period", 15, 5},
}};

// The keys outside the matrix: SHIFT LOCK shares PB0 bit 4 when engaged.
inline constexpr const char* kShiftLockControl = "Key Shift Lock";

} // namespace vitrine::cores::cbm2
