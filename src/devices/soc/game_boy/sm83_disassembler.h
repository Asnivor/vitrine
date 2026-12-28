// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace vitrine::devices {

struct Sm83Disassembly {
  std::string text; // "ld a, [hl+]", "ldh [$40], a"
  int length = 1;   // bytes
};

// One SM83 instruction at `address`, as the Game Boy's assemblers write it, read through `peek`. The eleven codes that
// stop the processor are "db $D3".
[[nodiscard]] Sm83Disassembly disassemble_sm83(std::uint16_t address,
                                               const std::function<std::uint8_t(std::uint16_t)>& peek);

} // namespace vitrine::devices
