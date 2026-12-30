// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <cstdint>
#include <functional>

namespace vitrine::devices {

// One CP1610 instruction at `address`, with General Instrument's mnemonics: "MVII #1234h,R1", "MVO@ R0,R4",
// "BEQ 5012h". Reads have no side effects. The length is in words. An immediate operand after an SDBD, which is an
// instruction of its own, is shown as the one value that its two words make.
[[nodiscard]] emu::Disassembly disassemble_cp1610(std::uint16_t address,
                                                  const std::function<std::uint16_t(std::uint16_t)>& read);

} // namespace vitrine::devices
