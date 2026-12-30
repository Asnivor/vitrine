// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <string>

namespace vitrine::devices {

// An instruction of Matsushita's MN1400 at `address`. `argument` is the byte after it, which the jumps have.
[[nodiscard]] std::string disassemble_mn1400(std::uint16_t address, std::uint8_t opcode, std::uint8_t argument);

} // namespace vitrine::devices
