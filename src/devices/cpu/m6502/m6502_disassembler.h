// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/m6502/m6502.h"

#include <cstdint>
#include <functional>
#include <string>

namespace vitrine::devices {

struct M6502Disassembly {
  std::string text;  // "LDA &1234,X"
  int length = 1;
};

// One instruction at `address`, read through `peek` (no side effects). Hex in the BBC's style (&).
// The NMOS part's undocumented opcodes have their usual names; the 65C12's undefined ones are NOPs.
[[nodiscard]] M6502Disassembly disassemble_m6502(std::uint16_t address,
                                                 const std::function<std::uint8_t(std::uint16_t)>& peek,
                                                 M6502Variant variant);

} // namespace vitrine::devices
