// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Emulation.Cores/CPUs/Z80A/NewDisassembler.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace vitrine::devices {

struct Z80Disassembly {
  std::string text;  // "LD A, 3Fh", "JR NZ, -05h", "LD (IX+12h), 00h"
  int length = 1;    // bytes
};

// One instruction at `address`, in BizHawk's format (so traces can be compared with BizHawk's):
// hex with an h suffix, relative jumps as their displacement, "RST $38", "IM $1", "OUT n, A" and
// "SET 0 (IX+d)->B". `read` must have no side effects.
// Differences: the displacement of "LD (IX+d), n" is read before the immediate (BizHawk swapped
// them), and opcode 0x69 is "LD L, C".
[[nodiscard]] Z80Disassembly disassemble_z80(std::uint16_t address, const std::function<std::uint8_t(std::uint16_t)>& read);
// The same with the ZX Spectrum Next's instructions.
[[nodiscard]] Z80Disassembly disassemble_z80n(std::uint16_t address, const std::function<std::uint8_t(std::uint16_t)>& read);

} // namespace vitrine::devices
