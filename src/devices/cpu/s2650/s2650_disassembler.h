// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace vitrine::devices {

struct S2650Disassembly {
  std::string text; // "LODI,R1 0Dh", "STRA,R0 *0F21h,R3+", "BCTR,UN 0123h"
  int length = 1;   // bytes
};

// One 2650 instruction at `address`, with Signetics' mnemonics. Reads have no side effects. What isn't an instruction
// is shown as a byte.
[[nodiscard]] S2650Disassembly disassemble_s2650(std::uint16_t address,
                                                 const std::function<std::uint8_t(std::uint16_t)>& read);

} // namespace vitrine::devices
