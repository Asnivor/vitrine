// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/sm510/sm510.h"

#include <cstdint>
#include <string>

namespace vitrine::devices {

struct Sm510Instruction {
  std::string text;
  int length = 1;
};

// Sharp's mnemonic and operands. `operand` is the byte that follows in the order that the program runs in. Addresses in
// long jumps and calls go through `translate`, for a debugger that numbers them in another order.
[[nodiscard]] Sm510Instruction disassemble_sm510(Sm510Model model, std::uint8_t opcode, std::uint8_t operand,
                                                 std::uint16_t (*translate)(std::uint16_t address) = nullptr);

// The place in a page of 64 that the program counter goes to from this one.
[[nodiscard]] constexpr std::uint16_t sm510_next_place(std::uint16_t place) {
  const bool alike = ((place >> 1 ^ place) & 1) == 0;
  return static_cast<std::uint16_t>((place & 0x3F) >> 1 | (alike ? 0x20 : 0));
}

} // namespace vitrine::devices
