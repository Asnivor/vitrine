// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once
#include "emu/services.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {
enum class AvrOp : std::uint8_t {
  Invalid,
  Nop,
  Movw,
  Muls,
  Mulsu,
  Fmul,
  Fmuls,
  Fmulsu,
  Cpc,
  Sbc,
  Add,
  Cpse,
  Cp,
  Sub,
  Adc,
  And,
  Eor,
  Or,
  Mov,
  Cpi,
  Sbci,
  Subi,
  Ori,
  Andi,
  Ld,
  St,
  Lds,
  Sts,
  Lpm,
  Pop,
  Push,
  Com,
  Neg,
  Swap,
  Inc,
  Asr,
  Lsr,
  Ror,
  Dec,
  Jmp,
  Call,
  Bset,
  Bclr,
  Ijmp,
  Icall,
  Ret,
  Reti,
  Sleep,
  Break,
  Wdr,
  Spm,
  Adiw,
  Sbiw,
  Cbi,
  Sbic,
  Sbi,
  Sbis,
  Mul,
  In,
  Out,
  Rjmp,
  Rcall,
  Ldi,
  Brbs,
  Brbc,
  Bld,
  Bst,
  Sbrc,
  Sbrs
};

// Register numbers, immediates and signed branches are common to execution and the debugger.
struct AvrInstruction {
  AvrOp op;
  int dest, source, operand, cycles;
  [[nodiscard]] bool wide() const {
    return op == AvrOp::Jmp || op == AvrOp::Call || op == AvrOp::Lds || op == AvrOp::Sts;
  }
};
const std::array<AvrInstruction, 65536>& avr_instructions();
emu::Disassembly disassemble_avr8(std::uint16_t address, std::uint16_t opcode, std::uint16_t next);
} // namespace vitrine::devices
