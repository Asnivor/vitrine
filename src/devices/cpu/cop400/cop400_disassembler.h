// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>
#include <string>

namespace vitrine::devices {

struct Cop400Instruction {
  std::string text;
  int length = 1;
};

// The instruction of the COP420, or of the COP410 or COP444, at `address`, in National Semiconductor's mnemonics.
[[nodiscard]] Cop400Instruction disassemble_cop420(std::span<const std::uint8_t> rom, std::uint16_t address);

} // namespace vitrine::devices
