// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <string>

namespace vitrine::devices {

// An instruction of architecture 4T, as the ARM7TDMI runs them: in ARM state, and in Thumb state. `next` is the
// halfword after a Thumb one, for the two halves of a BL.
[[nodiscard]] std::string arm7tdmi_disassemble(std::uint32_t address, std::uint32_t instruction);
[[nodiscard]] std::string thumb_disassemble(std::uint32_t address, std::uint16_t instruction, std::uint16_t next);

} // namespace vitrine::devices
