// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

namespace vitrine::devices {

// Decode the standard MCS-48 bus variant. Absolute transfers assume MB0.
emu::Disassembly disassemble_mcs48(std::uint16_t address, std::uint8_t opcode, std::uint8_t argument);

} // namespace vitrine::devices
