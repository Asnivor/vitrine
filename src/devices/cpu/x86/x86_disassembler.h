// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace vitrine::devices {

// Whose instructions to show: each decodes some opcodes the others don't have, or have for something else.
enum class X86Model : std::uint8_t { k8086, kV20, k80186, k80286, k80386, k80486 };

struct X86Disassembly {
  std::string text; // "MOV AX, [BX+SI-0Eh]", "REP MOVSW", "JNZ 01F4h"
  int length = 1;   // bytes, prefixes included
};

// One instruction at `offset` of its code segment, with Intel's mnemonics (upper case, hex with an h suffix) and the
// 8087's. `read` gives the byte at an offset of the segment and must have no side effects. `code32` is the segment's D
// bit on the 386 and later. A segment is shown only where a prefix overrides the default; an undefined opcode is "DB".
// The 8086's undocumented opcodes decode as the part behaves (60-6F as Jcc, C0 as RET n, 0F as POP CS). The V20's 8080
// mode is disassembled by disassemble_i8080.
[[nodiscard]] X86Disassembly disassemble_x86(std::uint32_t offset,
                                             const std::function<std::uint8_t(std::uint32_t)>& read,
                                             X86Model model, bool code32 = false);

} // namespace vitrine::devices
