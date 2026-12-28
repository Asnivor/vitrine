// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <string>

namespace vitrine::devices {

// An instruction of Mitsubishi's M58846. A short jump's text has the address in its own page, and a call's the one in
// the page 2, which are where they go outside of a subroutine and without an SP before them.
[[nodiscard]] std::string disassemble_melps4(std::uint16_t address, std::uint16_t opcode);

} // namespace vitrine::devices
