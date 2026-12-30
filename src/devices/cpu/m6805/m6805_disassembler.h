// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace vitrine::devices {

struct M6805Disassembly {
  std::string text; // "LDA  #12", "BRCLR 3,41,0E20"
  int length = 1;   // bytes
};

// One 6805 or 68HC05 instruction at `address`, in Motorola's notation with hex numbers, read through `peek`. What isn't
// one is "ILLEGAL".
[[nodiscard]] M6805Disassembly disassemble_m6805(std::uint16_t address,
                                                 const std::function<std::uint8_t(std::uint16_t)>& peek);

} // namespace vitrine::devices
