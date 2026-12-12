// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::cores::c16 {

// A key of the C16/C116/Plus/4 keyboard: its control name (BizHawk's style; BizHawk has no C16 core) and where it
// sits in the matrix: the 6529 at $FD30 drives a row low (`row`), the TED's $FF08 latch reads the bits (`bit`).
// The two SHIFT keys are one switch in the matrix; SHIFT LOCK latches it.
struct Key {
  const char* control;
  std::int8_t row;  // -1: not in the matrix
  std::int8_t bit;
};

inline constexpr int kShiftLock = -3;  // in `row` of SHIFT LOCK

inline constexpr std::array<Key, 66> kKeys = {{
    {"Key Escape", 6, 4},       {"Key 1", 7, 0},          {"Key 2", 7, 3},           {"Key 3", 1, 0},
    {"Key 4", 1, 3},            {"Key 5", 2, 0},          {"Key 6", 2, 3},           {"Key 7", 3, 0},
    {"Key 8", 3, 3},            {"Key 9", 4, 0},          {"Key 0", 4, 3},           {"Key Plus", 6, 6},
    {"Key Minus", 5, 6},        {"Key Equal", 6, 5},      {"Key Clear/Home", 7, 1},  {"Key Insert/Delete", 0, 0},
    {"Key Control", 7, 2},      {"Key Q", 7, 6},          {"Key W", 1, 1},           {"Key E", 1, 6},
    {"Key R", 2, 1},            {"Key T", 2, 6},          {"Key Y", 3, 1},           {"Key U", 3, 6},
    {"Key I", 4, 1},            {"Key O", 4, 6},          {"Key P", 5, 1},           {"Key At", 0, 7},
    {"Key Pound", 0, 2},        {"Key Asterisk", 6, 1},   {"Key Run/Stop", 7, 7},    {"Key Shift Lock", kShiftLock, 0},
    {"Key A", 1, 2},            {"Key S", 1, 5},          {"Key D", 2, 2},           {"Key F", 2, 5},
    {"Key G", 3, 2},            {"Key H", 3, 5},          {"Key J", 4, 2},           {"Key K", 4, 5},
    {"Key L", 5, 2},            {"Key Colon", 5, 5},      {"Key Semicolon", 6, 2},   {"Key Return", 0, 1},
    {"Key Commodore", 7, 5},    {"Key Left Shift", 1, 7}, {"Key Z", 1, 4},           {"Key X", 2, 7},
    {"Key C", 2, 4},            {"Key V", 3, 7},          {"Key B", 3, 4},           {"Key N", 4, 7},
    {"Key M", 4, 4},            {"Key Comma", 5, 7},      {"Key Period", 5, 4},      {"Key Slash", 6, 7},
    {"Key Right Shift", 1, 7},  {"Key Space", 7, 4},      {"Key Cursor Up", 5, 3},   {"Key Cursor Down", 5, 0},
    {"Key Cursor Left", 6, 0},  {"Key Cursor Right", 6, 3}, {"Key F1", 0, 4},        {"Key F2", 0, 5},
    {"Key F3", 0, 6},           {"Key Help", 0, 3},
}};

// The on-screen keyboard, as each machine's case lays it out.
enum class Layout { C16, C116, Plus4 };
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows(Layout layout);

} // namespace vitrine::cores::c16
