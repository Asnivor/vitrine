// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/avr8/avr8_disassembler.h"

#include <format>

namespace vitrine::devices {
namespace {
using enum AvrOp;
AvrInstruction decode(int word) {
  const int dest = word >> 4 & 31, source = (word & 15) | (word >> 5 & 16);
  const int high = 16 + (dest & 15), immediate = (word & 15) | (word >> 4 & 240);
  const int bit = word & 7;
  const int group = word >> 12;
  if (word == 0) {
    return {Nop, 0, 0, 0, 1};
  }
  if (word >= 0x100 && word < 0x400) {
    if (word < 0x200) {
      return {Movw, (dest & 15) * 2, (word & 15) * 2, 0, 1};
    }
    if (word < 0x300) {
      return {Muls, high, 16 + (word & 15), 0, 2};
    }
    constexpr AvrOp kMultiply[] = {Mulsu, Fmul, Fmuls, Fmulsu};
    return {kMultiply[(word >> 6 & 2) | (word >> 3 & 1)], 16 + (dest & 7), 16 + (word & 7), 0, 2};
  }
  if (group < 3) {
    constexpr AvrOp kRegister[] = {Invalid, Cpc, Sbc, Add, Cpse, Cp, Sub, Adc, And, Eor, Or, Mov};
    return {kRegister[word >> 10], dest, source, 0, 1};
  }
  if (group < 8 || group == 14) {
    constexpr AvrOp kImmediate[] = {Cpi, Sbci, Subi, Ori, Andi};
    return {group == 14 ? Ldi : kImmediate[group - 3], high, 0, immediate, 1};
  }
  // q is split over three fields. Plain Y and Z are the q=0 forms.
  if (group == 8 || group == 10) {
    int offset = (word & 7) | (word >> 7 & 24) | (word >> 8 & 32);
    return {(word & 512) != 0 ? St : Ld, dest, (word & 8) != 0 ? 28 : 30, offset, 2};
  }
  if (group == 11) {
    return {(word & 2048) != 0 ? Out : In, dest, 0, (word & 15) | (word >> 5 & 48), 1};
  }
  if (group == 12 || group == 13) {
    return {group == 12 ? Rjmp : Rcall, 0, 0, ((word + 2048) & 4095) - 2048, group == 12 ? 2 : 3};
  }
  if (group == 15) {
    if (word < 0xf800) {
      return {(word & 1024) != 0 ? Brbc : Brbs, 0, bit, (((word >> 3) + 64) & 127) - 64, 1};
    }
    constexpr AvrOp kBit[] = {Bld, Bst, Sbrc, Sbrs};
    return {(word & 8) == 0 ? kBit[word >> 9 & 3] : Invalid, dest, bit, 0, 1};
  }
  if (word >= 0x9c00) {
    return {Mul, dest, source, 0, 2};
  }
  if (word >= 0x9800) {
    constexpr AvrOp kIo[] = {Cbi, Sbic, Sbi, Sbis};
    return {kIo[word >> 8 & 3], word >> 3 & 31, bit, 0, (word & 256) != 0 ? 1 : 2};
  }
  if (word >= 0x9600) {
    return {(word & 256) != 0 ? Sbiw : Adiw, 24 + (dest & 3) * 2, 0, (word & 15) | (word >> 2 & 48), 2};
  }
  int mode = word & 15;
  if (word < 0x9400) {
    bool store = (word & 512) != 0;
    if (mode == 0) {
      return {store ? Sts : Lds, dest, 0, 0, 2};
    }
    if (mode == 15) {
      return {store ? Push : Pop, dest, 0, 0, 2};
    }
    if (!store && (mode == 4 || mode == 5)) {
      return {Lpm, dest, 30, mode == 5 ? -1 : 0, 3};
    }
    if (mode == 12 || mode == 1 || mode == 2 || mode == 9 || mode == 10 || mode == 13 || mode == 14) {
      return {store ? St : Ld, dest, mode >= 12 ? 26 : mode >= 9 ? 28 : 30, -(mode & 3), 2};
    }
  } else {
    if (mode >= 12) {
      return {mode >= 14 ? Call : Jmp, 0, 0, 0, mode >= 14 ? 4 : 3};
    }
    if ((word & 0xff0f) == 0x9408) {
      return {(word & 128) != 0 ? Bclr : Bset, 0, dest & 7, 0, 1};
    }
    switch (word) {
    case 0x9409:
      return {Ijmp, 0, 0, 0, 2};
    case 0x9509:
      return {Icall, 0, 0, 0, 3};
    case 0x9508:
      return {Ret, 0, 0, 0, 4};
    case 0x9518:
      return {Reti, 0, 0, 0, 4};
    case 0x9588:
      return {Sleep, 0, 0, 0, 1};
    case 0x9598:
      return {Break, 0, 0, 0, 1};
    case 0x95a8:
      return {Wdr, 0, 0, 0, 1};
    case 0x95c8:
      return {Lpm, 0, 30, 0, 3};
    case 0x95e8:
      return {Spm, 0, 0, 0, 4};
    default:
      break;
    }
    constexpr AvrOp kUnary[] = {Com, Neg, Swap, Inc, Invalid, Asr, Lsr, Ror, Invalid, Invalid, Dec, Invalid};
    return {kUnary[mode], dest, 0, 0, 1};
  }
  return {Invalid, 0, 0, 0, 1};
}
} // namespace

const std::array<AvrInstruction, 65536>& avr_instructions() {
  static std::array<AvrInstruction, 65536> table;
  static const bool kReady = [] {
    for (int i = 0; i < 65536; ++i) {
      table[i] = decode(i);
    }
    return true;
  }();
  (void)kReady;
  return table;
}

emu::Disassembly disassemble_avr8(std::uint16_t address, std::uint16_t opcode, std::uint16_t next) {
  using enum AvrOp;
  constexpr const char* kNames[] = {
      "INVALID", "NOP",   "MOVW", "MULS", "MULSU", "FMUL", "FMULS", "FMULSU", "CPC",   "SBC",  "ADD",  "CPSE",
      "CP",      "SUB",   "ADC",  "AND",  "EOR",   "OR",   "MOV",   "CPI",    "SBCI",  "SUBI", "ORI",  "ANDI",
      "LD",      "ST",    "LDS",  "STS",  "LPM",   "POP",  "PUSH",  "COM",    "NEG",   "SWAP", "INC",  "ASR",
      "LSR",     "ROR",   "DEC",  "JMP",  "CALL",  "BSET", "BCLR",  "IJMP",   "ICALL", "RET",  "RETI", "SLEEP",
      "BREAK",   "WDR",   "SPM",  "ADIW", "SBIW",  "CBI",  "SBIC",  "SBI",    "SBIS",  "MUL",  "IN",   "OUT",
      "RJMP",    "RCALL", "LDI",  "BRBS", "BRBC",  "BLD",  "BST",   "SBRC",   "SBRS"};
  auto [op, dest, source, value, cycles] = avr_instructions()[opcode];
  std::string text = kNames[static_cast<int>(op)];
  switch (op) {
  case Invalid:
    return {std::format(".word 0x{:04X}", opcode), 2};
  case Movw:
  case Muls:
  case Mulsu:
  case Fmul:
  case Fmuls:
  case Fmulsu:
  case Mul:
  case Cpc:
  case Sbc:
  case Add:
  case Cpse:
  case Cp:
  case Sub:
  case Adc:
  case And:
  case Eor:
  case Or:
  case Mov:
    text += std::format(" r{}, r{}", dest, source);
    break;
  case In:
  case Cpi:
  case Sbci:
  case Subi:
  case Ori:
  case Andi:
  case Ldi:
  case Adiw:
  case Sbiw:
    text += std::format(" r{}, 0x{:02X}", dest, value);
    break;
  case Out:
    text += std::format(" 0x{:02X}, r{}", value, dest);
    break;
  case Lds:
    text += std::format(" r{}, 0x{:04X}", dest, next);
    break;
  case Sts:
    text += std::format(" 0x{:04X}, r{}", next, dest);
    break;
  case Ld:
  case St:
  case Lpm: {
    std::string pointer = source == 26 ? "X" : source == 28 ? "Y" : "Z";
    if (value == -2) {
      pointer = "-" + pointer;
    }
    if (value == -1) {
      pointer += "+";
    }
    if (value > 0) {
      text += "D";
      pointer += "+" + std::to_string(value);
    }
    text += op == St ? std::format(" {}, r{}", pointer, dest) : std::format(" r{}, {}", dest, pointer);
    break;
  }
  case Pop:
  case Push:
  case Com:
  case Neg:
  case Swap:
  case Inc:
  case Asr:
  case Lsr:
  case Ror:
  case Dec:
    text += " r" + std::to_string(dest);
    break;
  case Bclr:
  case Bset:
    text += " " + std::to_string(source);
    break;
  case Cbi:
  case Sbi:
  case Sbic:
  case Sbis:
    text += std::format(" 0x{:02X}, {}", dest, source);
    break;
  case Bld:
  case Bst:
  case Sbrc:
  case Sbrs:
    text += std::format(" r{}, {}", dest, source);
    break;
  case Call:
  case Jmp:
    text += std::format(" 0x{:04X}", next * 2 & 65535);
    break;
  case Brbs:
  case Brbc:
    text += " " + std::to_string(source) + ",";
    [[fallthrough]];
  case Rjmp:
  case Rcall:
    text += std::format(" 0x{:04X}", (address + 2 + value * 2) & 65535);
    break;
  default:
    break;
  }
  return {text, avr_instructions()[opcode].wide() ? 4 : 2};
}
} // namespace vitrine::devices
