// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace vitrine::devices {

struct Z8000Disassembly {
  std::string text; // "LD R1,#%1234", "LDB RL0,<<3>>%4000(R2)", "JR NZ,%0210"
  int length = 2;   // bytes
};

// One instruction at `address` (the segment in bits 22 to 16) in Zilog's assembler notation, hexadecimal numbers with a
// percent sign. The same code reads differently in segmented and non-segmented mode. A code that means nothing comes
// out as DW. `read_word` gets even addresses.
[[nodiscard]] Z8000Disassembly disassemble_z8000(std::uint32_t address, bool segmented,
                                                 const std::function<std::uint16_t(std::uint32_t)>& read_word);

} // namespace vitrine::devices
