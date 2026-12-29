// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/b6000/b6000.h"

#include <cstdint>
#include <string>

namespace vitrine::devices {

// Rockwell's mnemonic and operands for an opcode.
[[nodiscard]] std::string disassemble_b6000(B6000Model model, std::uint8_t opcode);

} // namespace vitrine::devices
