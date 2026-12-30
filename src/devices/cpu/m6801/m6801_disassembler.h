// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Aaron Giles
// Derived from: MAME @ db241df3f0
//               src/devices/cpu/m6800/6800dasm.cpp, 6800dasm.h (the 6803's opcode table and formats)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.
// A standalone decoding function in Vitrine's disassembler style.

#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace vitrine::devices {

struct M6801Disassembly {
  std::string text;  // "LDA #$12", "STA $1234", "BRA $1010"
  int length = 1;    // bytes
};

// One MC6803 instruction at `address`, read through `peek` (no side effects). Illegal opcodes are "ILLEGAL"
// and one byte long (as MAME's 6803 disassembler shows them).
[[nodiscard]] M6801Disassembly disassemble_m6801(std::uint16_t address,
                                                 const std::function<std::uint8_t(std::uint16_t)>& peek);

// The same for Hitachi's HD6301, which adds AIM, OIM, EIM, TIM, XGDX and SLP.
[[nodiscard]] M6801Disassembly disassemble_hd6301(std::uint16_t address,
                                                  const std::function<std::uint8_t(std::uint16_t)>& peek);

} // namespace vitrine::devices
