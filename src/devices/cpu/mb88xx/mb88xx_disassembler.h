// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace vitrine::devices {

struct Mb88xxInstruction {
  std::string text;
  std::size_t length = 1;
};
// The instruction `opcode` of Fujitsu's MB8840 family, at `address` and with `operand` after it.
[[nodiscard]] Mb88xxInstruction disassemble_mb88xx(std::uint16_t address, std::uint8_t opcode, std::uint8_t operand);

} // namespace vitrine::devices
