// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <string>

namespace vitrine::devices {

// The instruction of a uPD777 in the manner of its maker's list: what goes where, "sk" for a skip, and the new L last.
// A jump's address is of eleven bits, so the instruction's own is wanted.
[[nodiscard]] std::string disassemble_upd777(std::uint16_t word, std::uint16_t address);

} // namespace vitrine::devices
