// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace vitrine::devices {

struct M6809Disassembly {
  std::string text;  // "LDA $1234,X", "PSHS CC,A,B", "LBRA $C0DE"
  int length = 1;    // bytes, prefixes included
};

// One instruction at `address`, read through `peek` (no side effects), in Motorola's notation ($ hex,
// "<$12" direct, "[,X++]" indirect). The undocumented opcodes have the names XRoar's tracer gives them (NEG*,
// NGC*, XDEC*, XCLR*, HCF*, RESET*, XADDD*, XADDU*...); an unknown one is "ILLEGAL".
[[nodiscard]] M6809Disassembly disassemble_m6809(std::uint16_t address,
                                                 const std::function<std::uint8_t(std::uint16_t)>& peek);

} // namespace vitrine::devices
