// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace vitrine::devices {

struct Lh5801Disassembly {
  std::string text;
  int length = 1;
};

// One LH5801 instruction, read through `peek` without side effects. Sharp's notation is used,
// including the FDh prefix for instructions on the ME1 address space.
[[nodiscard]] Lh5801Disassembly disassemble_lh5801(std::uint16_t address,
                                                   const std::function<std::uint8_t(std::uint16_t)>& peek);

} // namespace vitrine::devices
