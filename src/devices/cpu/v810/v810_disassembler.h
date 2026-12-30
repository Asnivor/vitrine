// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <string>

namespace vitrine::devices {

struct V810Disassembly {
  std::string text;
  int length = 2;
};

// `code` and `extra` are the halfwords at the address and after it, `nvc` for the Virtual Boy's own instructions. The
// operands come in NEC's order, the target last.
[[nodiscard]] V810Disassembly v810_disassemble(std::uint32_t address, std::uint32_t code, std::uint32_t extra,
                                               bool nvc);

} // namespace vitrine::devices
