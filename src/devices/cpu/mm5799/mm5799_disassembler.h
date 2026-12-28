// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <string>

namespace vitrine::devices {

// An instruction of National's MM5799 in its data book's mnemonics. `argument` is the byte after it, which LBL, LDF and
// LG have. Jumps show the chip's own addresses.
[[nodiscard]] std::string disassemble_mm5799(std::uint8_t opcode, std::uint8_t argument);

} // namespace vitrine::devices
