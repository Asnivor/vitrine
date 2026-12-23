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

// The instructions of the 1801VM1, or with them those that the 1801VM2 adds: MUL, DIV, ASH, ASHC, the floating point
// codes that it leaves to a program, and the HALT mode's own.
enum class Pdp11Codes : std::uint8_t { Vm1, Vm2 };

// One instruction at `address` in DEC's assembler notation, numbers in octal. A code that the processor doesn't know
// comes out as .WORD.
[[nodiscard]] Pdp11Disassembly disassemble_pdp11(std::uint16_t address,
                                                 const std::function<std::uint8_t(std::uint16_t)>& read,
                                                 Pdp11Codes codes = Pdp11Codes::Vm1);

} // namespace vitrine::devices
