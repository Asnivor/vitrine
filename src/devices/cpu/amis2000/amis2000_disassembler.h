// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <string>

namespace vitrine::devices {

// An instruction of AMI's S2152 at `address`. The texts of PP, and of those that change the file, have what the chip
// makes of the number and not its complement, which the program holds. A jump's has the place in its page, and JMS's
// the one in the page 15, which is where they go without a PP before them.
[[nodiscard]] std::string disassemble_amis2000(std::uint16_t address, std::uint8_t opcode);

} // namespace vitrine::devices
