// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace vitrine::devices {

struct W65816Disassembly {
  std::string text; // "LDA $E1C029,X"
  int length = 1;
};

// One instruction at a 24-bit `address`, read through `peek` (no side effects). The immediate operands' length depends
// on the processor's M and X flags, so the caller says how they stand: `memory8` and `index8`.
[[nodiscard]] W65816Disassembly disassemble_w65816(std::uint32_t address,
                                                   const std::function<std::uint8_t(std::uint32_t)>& peek, bool memory8,
                                                   bool index8);

} // namespace vitrine::devices
