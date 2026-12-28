// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <string>

namespace vitrine::devices {

struct Ucom4Instruction {
  std::string text;
  int length = 1;
};

// NEC's mnemonic and operand of an instruction of the uCOM-4 family, "?" for a byte that isn't one. `operand` is the
// byte after it.
[[nodiscard]] Ucom4Instruction disassemble_ucom4(std::uint16_t address, std::uint8_t opcode, std::uint8_t operand);

} // namespace vitrine::devices
