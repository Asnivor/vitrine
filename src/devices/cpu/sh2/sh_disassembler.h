// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <string>

namespace vitrine::devices {

// An instruction of the SH-1, or with `second` of the SH-2, in Hitachi's spelling. What is counted from the program is
// shown as the address that it comes to, unless the instruction follows a jump.
[[nodiscard]] std::string sh_disassemble(std::uint32_t address, std::uint32_t code, bool second);

} // namespace vitrine::devices
