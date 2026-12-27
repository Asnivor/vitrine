// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The ATmega644 instruction set shared by the interpreter and the debugger.
// Decode the first word once. A long instruction reads its second word from
// the current flash image, including after an SPM or savestate load.

#pragma once

#include "emu/services.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

namespace avr8 {

// AVR Instruction Set Manual, indirect addressing and instruction widths.
constexpr int kX = 26;
constexpr int kY = 28;
constexpr int kZ = 30;
constexpr int kWordBytes = 2;
constexpr int kOpcodeCount = 65536;
constexpr int kBitIndex = 0x07;
constexpr int kNibbleSign = 0x08;
constexpr int kPostIncrement = -1;
constexpr int kPreDecrement = -2;
} // namespace avr8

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
class AvrInstruction {
public:
  AvrInstruction() = default;
  AvrInstruction(AvrOp operation, int destination, int source, int operand, int cycles)
      : operation_(operation), destination_(destination), source_(source), operand_(operand), cycles_(cycles) {}

  [[nodiscard]] bool wide() const {
    return operation_ == AvrOp::Jmp || operation_ == AvrOp::Call || operation_ == AvrOp::Lds ||
           operation_ == AvrOp::Sts;
  }

private:
  template <class Link>
  friend class Avr8;
  friend emu::Disassembly disassemble_avr8(std::uint16_t address, std::uint16_t opcode, std::uint16_t next);

  AvrOp operation_ = AvrOp::Invalid;
  int destination_ = 0;
  int source_ = 0;
  int operand_ = 0;
  int cycles_ = 1;
};

const std::array<AvrInstruction, avr8::kOpcodeCount>& avr_instructions();
emu::Disassembly disassemble_avr8(std::uint16_t address, std::uint16_t opcode, std::uint16_t next);
} // namespace vitrine::devices
