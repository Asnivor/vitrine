// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/w65816/w65816_disassembler.h"

#include <array>
#include <cstdio>

namespace vitrine::devices {

namespace {

enum class Mode : std::uint8_t {
  Implied, Accumulator, Signature, ImmediateM, ImmediateX, Immediate8, Immediate16, Direct, DirectX, DirectY,
  DirectIndirect, DirectXIndirect, DirectIndirectY, DirectLong, DirectLongY, Absolute, AbsoluteX, AbsoluteY, Long,
  LongX, AbsoluteIndirect, AbsoluteXIndirect, AbsoluteIndirectLong, Relative, RelativeLong, StackRelative,
  StackRelativeIndirectY, BlockMove
};

struct Instruction {
  const char* name;
  Mode mode;
};

using enum Mode;

constexpr std::array<Instruction, 256> kInstructions = {{
    {"BRK", Signature}, {"ORA", DirectXIndirect}, {"COP", Signature}, {"ORA", StackRelative}, {"TSB", Direct},
    {"ORA", Direct}, {"ASL", Direct}, {"ORA", DirectLong}, {"PHP", Implied}, {"ORA", ImmediateM},
    {"ASL", Accumulator}, {"PHD", Implied}, {"TSB", Absolute}, {"ORA", Absolute}, {"ASL", Absolute}, {"ORA", Long},
    {"BPL", Relative}, {"ORA", DirectIndirectY}, {"ORA", DirectIndirect}, {"ORA", StackRelativeIndirectY},
    {"TRB", Direct}, {"ORA", DirectX}, {"ASL", DirectX}, {"ORA", DirectLongY}, {"CLC", Implied}, {"ORA", AbsoluteY},
    {"INC", Accumulator}, {"TCS", Implied}, {"TRB", Absolute}, {"ORA", AbsoluteX}, {"ASL", AbsoluteX}, {"ORA", LongX},
    {"JSR", Absolute}, {"AND", DirectXIndirect}, {"JSL", Long}, {"AND", StackRelative}, {"BIT", Direct},
    {"AND", Direct}, {"ROL", Direct}, {"AND", DirectLong}, {"PLP", Implied}, {"AND", ImmediateM},
    {"ROL", Accumulator}, {"PLD", Implied}, {"BIT", Absolute}, {"AND", Absolute}, {"ROL", Absolute}, {"AND", Long},
    {"BMI", Relative}, {"AND", DirectIndirectY}, {"AND", DirectIndirect}, {"AND", StackRelativeIndirectY},
    {"BIT", DirectX}, {"AND", DirectX}, {"ROL", DirectX}, {"AND", DirectLongY}, {"SEC", Implied}, {"AND", AbsoluteY},
    {"DEC", Accumulator}, {"TSC", Implied}, {"BIT", AbsoluteX}, {"AND", AbsoluteX}, {"ROL", AbsoluteX},
    {"AND", LongX}, {"RTI", Implied}, {"EOR", DirectXIndirect}, {"WDM", Signature}, {"EOR", StackRelative},
    {"MVP", BlockMove}, {"EOR", Direct}, {"LSR", Direct}, {"EOR", DirectLong}, {"PHA", Implied}, {"EOR", ImmediateM},
    {"LSR", Accumulator}, {"PHK", Implied}, {"JMP", Absolute}, {"EOR", Absolute}, {"LSR", Absolute}, {"EOR", Long},
    {"BVC", Relative}, {"EOR", DirectIndirectY}, {"EOR", DirectIndirect}, {"EOR", StackRelativeIndirectY},
    {"MVN", BlockMove}, {"EOR", DirectX}, {"LSR", DirectX}, {"EOR", DirectLongY}, {"CLI", Implied},
    {"EOR", AbsoluteY}, {"PHY", Implied}, {"TCD", Implied}, {"JMP", Long}, {"EOR", AbsoluteX}, {"LSR", AbsoluteX},
    {"EOR", LongX}, {"RTS", Implied}, {"ADC", DirectXIndirect}, {"PER", RelativeLong}, {"ADC", StackRelative},
    {"STZ", Direct}, {"ADC", Direct}, {"ROR", Direct}, {"ADC", DirectLong}, {"PLA", Implied}, {"ADC", ImmediateM},
    {"ROR", Accumulator}, {"RTL", Implied}, {"JMP", AbsoluteIndirect}, {"ADC", Absolute}, {"ROR", Absolute},
    {"ADC", Long}, {"BVS", Relative}, {"ADC", DirectIndirectY}, {"ADC", DirectIndirect},
    {"ADC", StackRelativeIndirectY}, {"STZ", DirectX}, {"ADC", DirectX}, {"ROR", DirectX}, {"ADC", DirectLongY},
    {"SEI", Implied}, {"ADC", AbsoluteY}, {"PLY", Implied}, {"TDC", Implied}, {"JMP", AbsoluteXIndirect},
    {"ADC", AbsoluteX}, {"ROR", AbsoluteX}, {"ADC", LongX}, {"BRA", Relative}, {"STA", DirectXIndirect},
    {"BRL", RelativeLong}, {"STA", StackRelative}, {"STY", Direct}, {"STA", Direct}, {"STX", Direct},
    {"STA", DirectLong}, {"DEY", Implied}, {"BIT", ImmediateM}, {"TXA", Implied}, {"PHB", Implied}, {"STY", Absolute},
    {"STA", Absolute}, {"STX", Absolute}, {"STA", Long}, {"BCC", Relative}, {"STA", DirectIndirectY},
    {"STA", DirectIndirect}, {"STA", StackRelativeIndirectY}, {"STY", DirectX}, {"STA", DirectX}, {"STX", DirectY},
    {"STA", DirectLongY}, {"TYA", Implied}, {"STA", AbsoluteY}, {"TXS", Implied}, {"TXY", Implied}, {"STZ", Absolute},
    {"STA", AbsoluteX}, {"STZ", AbsoluteX}, {"STA", LongX}, {"LDY", ImmediateX}, {"LDA", DirectXIndirect},
    {"LDX", ImmediateX}, {"LDA", StackRelative}, {"LDY", Direct}, {"LDA", Direct}, {"LDX", Direct},
    {"LDA", DirectLong}, {"TAY", Implied}, {"LDA", ImmediateM}, {"TAX", Implied}, {"PLB", Implied}, {"LDY", Absolute},
    {"LDA", Absolute}, {"LDX", Absolute}, {"LDA", Long}, {"BCS", Relative}, {"LDA", DirectIndirectY},
    {"LDA", DirectIndirect}, {"LDA", StackRelativeIndirectY}, {"LDY", DirectX}, {"LDA", DirectX}, {"LDX", DirectY},
    {"LDA", DirectLongY}, {"CLV", Implied}, {"LDA", AbsoluteY}, {"TSX", Implied}, {"TYX", Implied},
    {"LDY", AbsoluteX}, {"LDA", AbsoluteX}, {"LDX", AbsoluteY}, {"LDA", LongX}, {"CPY", ImmediateX},
    {"CMP", DirectXIndirect}, {"REP", Immediate8}, {"CMP", StackRelative}, {"CPY", Direct}, {"CMP", Direct},
    {"DEC", Direct}, {"CMP", DirectLong}, {"INY", Implied}, {"CMP", ImmediateM}, {"DEX", Implied}, {"WAI", Implied},
    {"CPY", Absolute}, {"CMP", Absolute}, {"DEC", Absolute}, {"CMP", Long}, {"BNE", Relative},
    {"CMP", DirectIndirectY}, {"CMP", DirectIndirect}, {"CMP", StackRelativeIndirectY}, {"PEI", DirectIndirect},
    {"CMP", DirectX}, {"DEC", DirectX}, {"CMP", DirectLongY}, {"CLD", Implied}, {"CMP", AbsoluteY}, {"PHX", Implied},
    {"STP", Implied}, {"JML", AbsoluteIndirectLong}, {"CMP", AbsoluteX}, {"DEC", AbsoluteX}, {"CMP", LongX},
    {"CPX", ImmediateX}, {"SBC", DirectXIndirect}, {"SEP", Immediate8}, {"SBC", StackRelative}, {"CPX", Direct},
    {"SBC", Direct}, {"INC", Direct}, {"SBC", DirectLong}, {"INX", Implied}, {"SBC", ImmediateM}, {"NOP", Implied},
    {"XBA", Implied}, {"CPX", Absolute}, {"SBC", Absolute}, {"INC", Absolute}, {"SBC", Long}, {"BEQ", Relative},
    {"SBC", DirectIndirectY}, {"SBC", DirectIndirect}, {"SBC", StackRelativeIndirectY}, {"PEA", Immediate16},
    {"SBC", DirectX}, {"INC", DirectX}, {"SBC", DirectLongY}, {"SED", Implied}, {"SBC", AbsoluteY}, {"PLX", Implied},
    {"XCE", Implied}, {"JSR", AbsoluteXIndirect}, {"SBC", AbsoluteX}, {"INC", AbsoluteX}, {"SBC", LongX},
}};

} // namespace

W65816Disassembly disassemble_w65816(std::uint32_t address, const std::function<std::uint8_t(std::uint32_t)>& peek,
                                     bool memory8, bool index8) {
  const auto byte_at = [&](int offset) -> unsigned {
    // An instruction's bytes come from its own bank: PC wraps within it.
    return peek((address & 0xFF0000) | ((address + static_cast<std::uint32_t>(offset)) & 0xFFFF));
  };
  const Instruction& instruction = kInstructions[byte_at(0)];
  const unsigned byte = byte_at(1);
  const unsigned word = byte | (byte_at(2) << 8);
  const unsigned bank = byte_at(3);
  char operand[24] = "";
  int length = 1;
  // An operand of one, two or three bytes in its mode's notation.
  const auto one = [&](const char* format) {
    std::snprintf(operand, sizeof operand, format, byte);
    length = 2;
  };
  const auto two = [&](const char* format) {
    std::snprintf(operand, sizeof operand, format, word);
    length = 3;
  };
  const auto three = [&](const char* format) {
    std::snprintf(operand, sizeof operand, format, bank, word);
    length = 4;
  };
  switch (instruction.mode) {
  case Implied: break;
  case Accumulator: std::snprintf(operand, sizeof operand, " A"); break;
  case Signature: one(" $%02X"); break;
  case ImmediateM:
    if (memory8) {
      one(" #$%02X");
    } else {
      two(" #$%04X");
    }
    break;
  case ImmediateX:
    if (index8) {
      one(" #$%02X");
    } else {
      two(" #$%04X");
    }
    break;
  case Immediate8: one(" #$%02X"); break;
  case Immediate16: two(" $%04X"); break;
  case Direct: one(" $%02X"); break;
  case DirectX: one(" $%02X,X"); break;
  case DirectY: one(" $%02X,Y"); break;
  case DirectIndirect: one(" ($%02X)"); break;
  case DirectXIndirect: one(" ($%02X,X)"); break;
  case DirectIndirectY: one(" ($%02X),Y"); break;
  case DirectLong: one(" [$%02X]"); break;
  case DirectLongY: one(" [$%02X],Y"); break;
  case Absolute: two(" $%04X"); break;
  case AbsoluteX: two(" $%04X,X"); break;
  case AbsoluteY: two(" $%04X,Y"); break;
  case Long: three(" $%02X%04X"); break;
  case LongX: three(" $%02X%04X,X"); break;
  case AbsoluteIndirect: two(" ($%04X)"); break;
  case AbsoluteXIndirect: two(" ($%04X,X)"); break;
  case AbsoluteIndirectLong: two(" [$%04X]"); break;
  case StackRelative: one(" $%02X,S"); break;
  case StackRelativeIndirectY: one(" ($%02X,S),Y"); break;
  case Relative:
    std::snprintf(operand, sizeof operand, " $%04X",
                  static_cast<unsigned>(address + 2 + static_cast<unsigned>(static_cast<std::int8_t>(byte))) & 0xFFFF);
    length = 2;
    break;
  case RelativeLong:
    std::snprintf(operand, sizeof operand, " $%04X", static_cast<unsigned>(address + 3 + word) & 0xFFFF);
    length = 3;
    break;
  case BlockMove: // the destination bank is first in memory, the source first in the assembler's notation
    std::snprintf(operand, sizeof operand, " $%02X,$%02X", word >> 8, byte);
    length = 3;
    break;
  }
  return {std::string(instruction.name) + operand, length};
}

} // namespace vitrine::devices
