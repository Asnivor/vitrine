// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace vitrine::devices {

struct F8Disassembly {
  std::string text; // "LI H'12'", "BNZ H'1234'"
  int length = 1;   // bytes
};

// One F8 instruction at `address`, in Fairchild's notation, read through `peek`. What isn't one is "ILLEGAL".
[[nodiscard]] F8Disassembly disassemble_f8(std::uint16_t address,
                                           const std::function<std::uint8_t(std::uint16_t)>& peek);

} // namespace vitrine::devices
