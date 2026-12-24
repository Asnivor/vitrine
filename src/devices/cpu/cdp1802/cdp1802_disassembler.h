// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace vitrine::devices {

struct Cdp1802Disassembly {
  std::string text; // "LDI 12h", "BNZ 0134h", "SEP R3"
  int length = 1;   // bytes
};

// One instruction at `address` with RCA's mnemonics. Reads have no side effects. 68, which is not an instruction of the
// 1802, is shown as a byte.
[[nodiscard]] Cdp1802Disassembly disassemble_cdp1802(std::uint16_t address,
                                                     const std::function<std::uint8_t(std::uint16_t)>& read);

} // namespace vitrine::devices
