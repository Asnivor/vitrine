// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace vitrine::devices {

struct Upd7801Disassembly {
  std::string text; // "MVI  A,12", "OFFIW 80,01"
  int length = 1;   // bytes
};

// One uPD7801 instruction at `address`, in NEC's notation with hex numbers, read through `peek`. What isn't one is
// "ILLEGAL". An address in V's page is its two digits.
[[nodiscard]] Upd7801Disassembly disassemble_upd7801(std::uint16_t address,
                                                     const std::function<std::uint8_t(std::uint16_t)>& peek);

} // namespace vitrine::devices
