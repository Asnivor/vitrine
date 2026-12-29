// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <string>

namespace vitrine::devices {

// Hitachi's mnemonic and operand of an instruction of the HMCS40 family, "?" for a word that isn't one. `translate`
// turns the place in a page that a branch or a call goes to into another numbering, for a debugger that has one.
[[nodiscard]] std::string disassemble_hmcs40(std::uint16_t opcode,
                                             std::uint16_t (*translate)(std::uint16_t place) = nullptr);

} // namespace vitrine::devices
