// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace vitrine::devices {

struct CapricornDisassembly {
  std::string text; // "DRP R40", "LDMD DR,=8000h", "PUBD DR,+AR", "JNZ 01F2h"
  int length = 1;   // bytes
};

// One Capricorn instruction at `address`, with the mnemonics of HP's Assembler ROM. The operands are the registers
// that DRP and ARP point at, which the instruction doesn't say: they show as DR and AR. A multi-byte literal is as
// long as the registers from DRP to their boundary, so its length isn't in the instruction either: give `drp` (the
// pointer as it will be there) if it is known, or -1 for the two bytes of a register pair. Reads have no side
// effects.
[[nodiscard]] CapricornDisassembly disassemble_capricorn(std::uint16_t address,
                                                         const std::function<std::uint8_t(std::uint16_t)>& read,
                                                         int drp = -1);

} // namespace vitrine::devices
