// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <string>

namespace vitrine::devices {

// An instruction of General Instrument's PIC165x, in the mnemonics that Microchip kept.
[[nodiscard]] std::string disassemble_pic165x(std::uint16_t opcode);

} // namespace vitrine::devices
