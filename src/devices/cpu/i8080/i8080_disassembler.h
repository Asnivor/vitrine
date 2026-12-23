// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace vitrine::devices {

struct I8080Disassembly {
  std::string text;  // "MOV A, B", "LXI H, 1234h", "JMP 0100h"
  int length = 1;    // bytes
};

// One instruction at `address` with Intel's 8080 mnemonics (upper case, hex with an h suffix, no
// side effects). The undocumented opcodes decode as the part behaves: CB as JMP, D9 as RET,
// DD/ED/FD as CALL and 08/10/18/20/28/30/38 as NOP.
[[nodiscard]] I8080Disassembly disassemble_i8080(std::uint16_t address,
                                                 const std::function<std::uint8_t(std::uint16_t)>& read);

// The same for the 8085: its RIM and SIM, and the ten instructions Intel left out of its manuals.
[[nodiscard]] I8080Disassembly disassemble_i8085(std::uint16_t address,
                                                 const std::function<std::uint8_t(std::uint16_t)>& read);

} // namespace vitrine::devices
