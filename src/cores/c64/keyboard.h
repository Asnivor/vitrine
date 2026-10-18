// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>

namespace vitrine::cores::c64 {

// A key of the C64's keyboard: its control name (BizHawk's C64Hawk's, verbatim and in its order, so
// movie input logs stay exchangeable) and where it sits in the matrix: CIA1's port A drives a column
// low, port B reads the rows. RESTORE is not in the matrix (it pulls NMI), nor SHIFT LOCK (it latches
// the left SHIFT).
struct Key {
  const char* control;
  std::int8_t column;  // CIA1 PA bit, or -1
  std::int8_t row;     // CIA1 PB bit, or -1
};

inline constexpr int kRestore = -2;    // in `row` of RESTORE
inline constexpr int kShiftLock = -3;  // in `row` of SHIFT LOCK

inline constexpr std::array<Key, 66> kKeys = {{
    {"Key Left Arrow", 7, 1},    {"Key 1", 7, 0},          {"Key 2", 7, 3},          {"Key 3", 1, 0},
    {"Key 4", 1, 3},             {"Key 5", 2, 0},          {"Key 6", 2, 3},          {"Key 7", 3, 0},
    {"Key 8", 3, 3},             {"Key 9", 4, 0},          {"Key 0", 4, 3},          {"Key Plus", 5, 0},
    {"Key Minus", 5, 3},         {"Key Pound", 6, 0},      {"Key Clear/Home", 6, 3}, {"Key Insert/Delete", 0, 0},
    {"Key Control", 7, 2},       {"Key Q", 7, 6},          {"Key W", 1, 1},          {"Key E", 1, 6},
    {"Key R", 2, 1},             {"Key T", 2, 6},          {"Key Y", 3, 1},          {"Key U", 3, 6},
    {"Key I", 4, 1},             {"Key O", 4, 6},          {"Key P", 5, 1},          {"Key At", 5, 6},
    {"Key Asterisk", 6, 1},      {"Key Up Arrow", 6, 6},   {"Key Restore", -1, kRestore},
    {"Key Run/Stop", 7, 7},      {"Key Lck", -1, kShiftLock}, {"Key A", 1, 2},        {"Key S", 1, 5},
    {"Key D", 2, 2},             {"Key F", 2, 5},          {"Key G", 3, 2},          {"Key H", 3, 5},
    {"Key J", 4, 2},             {"Key K", 4, 5},          {"Key L", 5, 2},          {"Key Colon", 5, 5},
    {"Key Semicolon", 6, 2},     {"Key Equal", 6, 5},      {"Key Return", 0, 1},
    {"Key Commodore", 7, 5},     {"Key Left Shift", 1, 7}, {"Key Z", 1, 4},          {"Key X", 2, 7},
    {"Key C", 2, 4},             {"Key V", 3, 7},          {"Key B", 3, 4},          {"Key N", 4, 7},
    {"Key M", 4, 4},             {"Key Comma", 5, 7},      {"Key Period", 5, 4},     {"Key Slash", 6, 7},
    {"Key Right Shift", 6, 4},   {"Key Cursor Up/Down", 0, 7}, {"Key Cursor Left/Right", 0, 2},
    {"Key Space", 7, 4},
    {"Key F1", 0, 4},            {"Key F3", 0, 5},         {"Key F5", 0, 6},         {"Key F7", 0, 3},
}};

} // namespace vitrine::cores::c64
