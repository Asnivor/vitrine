// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace vitrine::devices {

struct Ez80Disassembly {
  std::string text; // "LD HL, 0B0000h", "LD.LIL (IX+05h), BC"
  int length = 1;
};

// One instruction of the eZ80's at `address`, in the mode that `adl` says, read through `peek` (no side effects). The
// names are those of Zilog's manual, with the numbers and the registers written as our Z80's disassembler does.
[[nodiscard]] Ez80Disassembly disassemble_ez80(std::uint32_t address, bool adl,
                                               const std::function<std::uint8_t(std::uint32_t)>& peek);

} // namespace vitrine::devices
