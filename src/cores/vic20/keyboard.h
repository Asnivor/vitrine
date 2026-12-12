// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>

namespace vitrine::cores::vic20 {

// A key of the VIC-20's keyboard: its control name and where it sits in the matrix. BizHawk has no VIC-20 core;
// the names are its C64 core's (the C64's keyboard is the VIC-20's, key for key), in the same order, so a
// player's bindings carry over. VIA2's port B drives a column low (PB0-PB7), port A reads the rows (PA0-PA7); the
// KERNAL's key code is column x 8 + row (its decode table at $EC5E: 1, 3, 5, 7, 9, +, pound, DEL for column 0, as
// MAME's vic20.cpp has them; VICE's vic20via2.c table is drawn the other way round). RESTORE is not in the matrix
// (it is VIA1's CA1, the NMI), nor SHIFT LOCK (it latches the left SHIFT).
struct Key {
  const char* control;
  std::int8_t column;  // VIA2 PB bit, or -1
  std::int8_t row;     // VIA2 PA bit, or a special
};

inline constexpr int kRestore = -2;    // in `row` of RESTORE
inline constexpr int kShiftLock = -3;  // in `row` of SHIFT LOCK

inline constexpr std::array<Key, 66> kKeys = {{
    {"Key Left Arrow", 1, 0},    {"Key 1", 0, 0},          {"Key 2", 7, 0},          {"Key 3", 0, 1},
    {"Key 4", 7, 1},             {"Key 5", 0, 2},          {"Key 6", 7, 2},          {"Key 7", 0, 3},
    {"Key 8", 7, 3},             {"Key 9", 0, 4},          {"Key 0", 7, 4},          {"Key Plus", 0, 5},
    {"Key Minus", 7, 5},         {"Key Pound", 0, 6},      {"Key Clear/Home", 7, 6}, {"Key Insert/Delete", 0, 7},
    {"Key Control", 2, 0},       {"Key Q", 6, 0},          {"Key W", 1, 1},          {"Key E", 6, 1},
    {"Key R", 1, 2},             {"Key T", 6, 2},          {"Key Y", 1, 3},          {"Key U", 6, 3},
    {"Key I", 1, 4},             {"Key O", 6, 4},          {"Key P", 1, 5},          {"Key At", 6, 5},
    {"Key Asterisk", 1, 6},      {"Key Up Arrow", 6, 6},   {"Key Restore", -1, kRestore},
    {"Key Run/Stop", 3, 0},      {"Key Lck", -1, kShiftLock}, {"Key A", 2, 1},        {"Key S", 5, 1},
    {"Key D", 2, 2},             {"Key F", 5, 2},          {"Key G", 2, 3},          {"Key H", 5, 3},
    {"Key J", 2, 4},             {"Key K", 5, 4},          {"Key L", 2, 5},          {"Key Colon", 5, 5},
    {"Key Semicolon", 2, 6},     {"Key Equal", 5, 6},      {"Key Return", 1, 7},
    {"Key Commodore", 5, 0},     {"Key Left Shift", 3, 1}, {"Key Z", 4, 1},          {"Key X", 3, 2},
    {"Key C", 4, 2},             {"Key V", 3, 3},          {"Key B", 4, 3},          {"Key N", 3, 4},
    {"Key M", 4, 4},             {"Key Comma", 3, 5},      {"Key Period", 4, 5},     {"Key Slash", 3, 6},
    {"Key Right Shift", 4, 6},   {"Key Cursor Up/Down", 3, 7}, {"Key Cursor Left/Right", 2, 7},
    {"Key Space", 4, 0},
    {"Key F1", 4, 7},            {"Key F3", 5, 7},         {"Key F5", 6, 7},         {"Key F7", 7, 7},
}};

} // namespace vitrine::cores::vic20
