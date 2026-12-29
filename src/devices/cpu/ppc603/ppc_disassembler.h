// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <string>

namespace vitrine::devices {

// An instruction of the PowerPC 603 in Motorola's spelling, with the usual short forms: li, mr, blr, bne, slwi. A
// branch shows the address that it goes to.
[[nodiscard]] std::string ppc_disassemble(std::uint32_t address, std::uint32_t word);

} // namespace vitrine::devices
