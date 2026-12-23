// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace vitrine::devices {

struct Pdp11Disassembly {
  std::string text; // "MOV #1000,SP", "BNE 100234", "EMT 16"
  int length = 2;   // bytes
};

// One instruction at `address` in DEC's assembler notation, numbers in octal. It knows what the 1801VM1 runs; any other
// code comes out as .WORD.
[[nodiscard]] Pdp11Disassembly disassemble_pdp11(std::uint16_t address,
                                                 const std::function<std::uint8_t(std::uint16_t)>& read);

} // namespace vitrine::devices
