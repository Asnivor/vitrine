// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/controller.h"
#include "emu/services.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace vitrine::cores::lynx {

// One key of the Lynx's keyboard and where the matrix reads it: the line the port selects (0-9) and the bit
// on that line (0-7, active low). From MAME's camplynx driver (the machine's 10 keyboard rows, read at ports
// &80, &180 ... &980) and the review's photographs of the keyboard (PCW, March 1983).
struct MatrixKey {
  const char* control;  // the controller button's name
  int line;
  std::uint8_t bit;
};

inline constexpr std::array<MatrixKey, 50> kMatrix{{
    {"Key Shift", 0, 7},        {"Key Break", 0, 6},      {"Key Down", 0, 5},
    {"Key Up", 0, 4},           {"Key 1", 0, 0},          {"Key C", 1, 5},
    {"Key D", 1, 4},            {"Key X", 1, 3},          {"Key E", 1, 2},
    {"Key 4", 1, 1},            {"Key 3", 1, 0},          {"Key Control", 2, 6},
    {"Key A", 2, 5},            {"Key S", 2, 4},          {"Key Z", 2, 3},
    {"Key W", 2, 2},            {"Key Q", 2, 1},          {"Key 2", 2, 0},
    {"Key F", 3, 5},            {"Key G", 3, 4},          {"Key V", 3, 3},
    {"Key T", 3, 2},            {"Key R", 3, 1},          {"Key 5", 3, 0},
    {"Key B", 4, 5},            {"Key N", 4, 4},          {"Key Space", 4, 3},
    {"Key H", 4, 2},            {"Key Y", 4, 1},          {"Key 6", 4, 0},
    {"Key J", 5, 5},            {"Key M", 5, 3},          {"Key U", 5, 2},
    {"Key 8", 5, 1},            {"Key 7", 5, 0},          {"Key K", 6, 5},
    {"Key Comma", 6, 3},        {"Key O", 6, 2},          {"Key I", 6, 1},
    {"Key 9", 6, 0},            {"Key Semicolon", 7, 5},  {"Key Period", 7, 3},
    {"Key L", 7, 2},            {"Key P", 7, 1},          {"Key 0", 7, 0},
    {"Key Colon", 8, 5},        {"Key Slash", 8, 3},      {"Key Bracket Left", 8, 2},
    {"Key At", 8, 1},           {"Key Minus", 8, 0},
}};

// The rows on the right of the matrix: Return, Delete, the arrows, the right bracket and End.
inline constexpr std::array<MatrixKey, 6> kMatrixLine9{{
    {"Key Right", 9, 5},
    {"Key End", 9, 4},
    {"Key Return", 9, 3},
    {"Key Left", 9, 2},
    {"Key Bracket Right", 9, 1},
    {"Key Delete", 9, 0},
}};

// The keyboard as the machine's rows, for the on-screen keyboard: a typewriter's four rows, the control keys
// on the left (CONTROL, the up and down arrows, SHIFT LOCK and SHIFT) and on the right (BREAK, DELETE, the left
// and right arrows, SHIFT and RETURN). Each key's legends are the machine's: the letter or symbol, the shifted
// symbol above it, and the BASIC keyword the machine prints below it.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

// Every key's control name, in the order the matrix and the right-hand row read it.
[[nodiscard]] std::vector<std::string> key_controls();

} // namespace vitrine::cores::lynx
