// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::cores {

// The 8080's opcodes whose fetch takes five states, not four (Intel, 8080 Microcomputer Systems User's Manual): for a
// machine that makes the CPU wait in each of its machine cycles.
inline constexpr std::array<bool, 256> kI8080LongFetch = [] {
  std::array<bool, 256> table{};
  for (int opcode = 0; opcode < 256; ++opcode) {
    const bool move = opcode >= 0x40 && opcode < 0x80 && (opcode & 7) != 6 && ((opcode >> 3) & 7) != 6;
    const bool step = opcode < 0x40 && ((opcode & 6) == 4) && ((opcode >> 3) & 7) != 6; // INR, DCR
    const bool step_pair = opcode < 0x40 && (opcode & 7) == 3;                          // INX, DCX
    const bool stack = opcode >= 0xC0 && ((opcode & 7) == 0 || (opcode & 7) == 4 || (opcode & 7) == 5 ||
                                          (opcode & 7) == 7 || opcode == 0xE9 || opcode == 0xF9);
    table[static_cast<std::size_t>(opcode)] = move || step || step_pair || stack;
  }
  return table;
}();

} // namespace vitrine::cores
