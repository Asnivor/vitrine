// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace vitrine::devices {

struct Csg4510Disassembly {
  std::string text;  // "LDA ($12),Z"
  int length = 1;
};

// One instruction of the CSG 4510's (the 65CE02's) at `address`, read through `peek` (no side effects), with the
// names of the C64DX System Specification.
[[nodiscard]] Csg4510Disassembly disassemble_csg4510(std::uint16_t address,
                                                     const std::function<std::uint8_t(std::uint16_t)>& peek);

} // namespace vitrine::devices
