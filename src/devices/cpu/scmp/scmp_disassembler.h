// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace vitrine::devices {

struct ScmpDisassembly {
  std::string text; // "LDI 0Dh", "ST @1(P1)", "JNZ 0F21h", "XPPC P3"
  int length = 1;   // bytes
};

// One SC/MP instruction at `address`, with National's mnemonics. Reads have no side effects. What isn't an instruction
// is shown as a byte.
[[nodiscard]] ScmpDisassembly disassemble_scmp(std::uint16_t address,
                                               const std::function<std::uint8_t(std::uint16_t)>& read);

} // namespace vitrine::devices
