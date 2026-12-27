// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// ATmega644 decoding and assembly syntax from the AVR Instruction Set Manual.
// The execution table holds the base clocks. Taken branches and skips add
// clocks at execution time, when the condition and next word are known.

#include "devices/cpu/avr8/avr8_disassembler.h"

#include <format>

namespace vitrine::devices {

using namespace avr8;

namespace {

using enum AvrOp;

// Operand fields in the AVR encodings. Rd is contiguous, but Rr has
// its fifth bit above Rd. Immediate arithmetic addresses only r16..r31.
constexpr int kRegisterIndex = 0x1f;
constexpr int kUpperBank = 16;
constexpr int kLowNibble = 0x0f;
constexpr int kHighNibble = 0xf0;
constexpr int kRegisterPairIndex = 0x03;
constexpr int kShortRegister = 0x07;
constexpr int kWordImmediateHigh = 0x30;
constexpr int kFirstWordPair = 24;
constexpr int kIoHigh = 0x30;
constexpr int kStoreBit = 0x0200;
constexpr int kOutputBit = 0x0800;
constexpr int kBranchClear = 0x0400;
constexpr int kClearStatus = 0x0080;
constexpr int kIoSkip = 0x0100;
constexpr int kSubtractWord = 0x0100;
constexpr int kBitOpcode = 0x03;
constexpr int kStatusOpcodeMask = 0xff0f;
constexpr int kStatusOpcode = 0x9408;
constexpr int kDisplacementLow = 0x07;
constexpr int kDisplacementMiddle = 0x18;
constexpr int kDisplacementHigh = 0x20;
constexpr int kUseY = 0x08;
constexpr int kReservedBit = 0x08;
constexpr int kJumpSign = 0x800;
constexpr int kJumpOffset = 0xfff;
constexpr int kBranchSign = 0x40;
constexpr int kBranchOffset = 0x7f;
constexpr int kFlashAddress = 0xffff;

// Instruction Set Summary, enhanced AVR with a two-byte return address.
constexpr int kSingleClock = 1;
constexpr int kTransferClocks = 2;
constexpr int kMultiplyClocks = 2;
constexpr int kWordArithmeticClocks = 2;
constexpr int kJumpClocks = 2;
constexpr int kCallClocks = 3;
constexpr int kAbsoluteJumpClocks = 3;
constexpr int kAbsoluteCallClocks = 4;
constexpr int kReturnClocks = 4;
constexpr int kLpmClocks = 3;
constexpr int kSpmClocks = 4;

AvrInstruction decode(int word) {
  const int destination = word >> 4 & kRegisterIndex;
  const int source = (word & kLowNibble) | (word >> 5 & kUpperBank);
  const int upper_register = kUpperBank + (destination & kLowNibble);
  const int immediate = (word & kLowNibble) | (word >> 4 & kHighNibble);
  const int bit = word & kBitIndex;
  const int group = word >> 12;
  if (word == 0) {
    return {Nop, 0, 0, 0, kSingleClock};
  }

  // MOVW encodes pairs. Signed and fractional multiplies have smaller banks.
  if (word >= 0x100 && word < 0x400) {
    if (word < 0x200) {
      return {Movw, (destination & kLowNibble) * 2, (word & kLowNibble) * 2, 0, kSingleClock};
    }
    if (word < 0x300) {
      return {Muls, upper_register, kUpperBank + (word & kLowNibble), 0, kMultiplyClocks};
    }
    constexpr int kFractionalSigned = 0x02;
    constexpr int kFractionalVariant = 0x01;
    constexpr AvrOp kMultiply[] = {Mulsu, Fmul, Fmuls, Fmulsu};
    return {kMultiply[(word >> 6 & kFractionalSigned) | (word >> 3 & kFractionalVariant)],
            kUpperBank + (destination & kShortRegister), kUpperBank + (word & kShortRegister), 0, kMultiplyClocks};
  }

  // Register-register and immediate ALU groups use the high opcode bits.
  if (group < 3) {
    constexpr AvrOp kRegister[] = {Invalid, Cpc, Sbc, Add, Cpse, Cp, Sub, Adc, And, Eor, Or, Mov};
    return {kRegister[word >> 10], destination, source, 0, kSingleClock};
  }
  if (group < 8 || group == 14) {
    constexpr AvrOp kImmediate[] = {Cpi, Sbci, Subi, Ori, Andi};
    return {group == 14 ? Ldi : kImmediate[group - 3], upper_register, 0, immediate, kSingleClock};
  }

  // q is split over three fields. Plain Y and Z are the q=0 forms.
  if (group == 8 || group == 10) {
    const int offset = (word & kDisplacementLow) | (word >> 7 & kDisplacementMiddle) | (word >> 8 & kDisplacementHigh);
    return {(word & kStoreBit) != 0 ? St : Ld, destination, (word & kUseY) != 0 ? kY : kZ, offset, kTransferClocks};
  }
  if (group == 11) {
    return {(word & kOutputBit) != 0 ? Out : In, destination, 0, (word & kLowNibble) | (word >> 5 & kIoHigh),
            kSingleClock};
  }

  // Relative control transfers count words from the following instruction.
  if (group == 12 || group == 13) {
    return {group == 12 ? Rjmp : Rcall, 0, 0, ((word + kJumpSign) & kJumpOffset) - kJumpSign,
            group == 12 ? kJumpClocks : kCallClocks};
  }
  if (group == 15) {
    if (word < 0xf800) {
      return {(word & kBranchClear) != 0 ? Brbc : Brbs, 0, bit,
              (((word >> 3) + kBranchSign) & kBranchOffset) - kBranchSign, kSingleClock};
    }
    constexpr AvrOp kBit[] = {Bld, Bst, Sbrc, Sbrs};
    return {(word & kReservedBit) == 0 ? kBit[word >> 9 & kBitOpcode] : Invalid, destination, bit, 0, kSingleClock};
  }

  // The 0x9xxx group combines multiplication, I/O bits, word arithmetic,
  // indirect memory access and the fixed system instructions.
  if (word >= 0x9c00) {
    return {Mul, destination, source, 0, kMultiplyClocks};
  }
  if (word >= 0x9800) {
    constexpr AvrOp kIo[] = {Cbi, Sbic, Sbi, Sbis};
    return {kIo[word >> 8 & kBitOpcode], word >> 3 & kRegisterIndex, bit, 0,
            (word & kIoSkip) != 0 ? kSingleClock : kTransferClocks};
  }
  if (word >= 0x9600) {
    return {(word & kSubtractWord) != 0 ? Sbiw : Adiw, kFirstWordPair + (destination & kRegisterPairIndex) * 2, 0,
            (word & kLowNibble) | (word >> 2 & kWordImmediateHigh), kWordArithmeticClocks};
  }

  // Low nibble of the indirect addressing forms (Instruction Set Manual, LD/ST).
  enum AddressMode {
    Direct = 0,
    ZPlus = 1,
    MinusZ = 2,
    Program = 4,
    ProgramPlus = 5,
    YPlus = 9,
    MinusY = 10,
    X = 12,
    XPlus = 13,
    MinusX = 14,
    Stack = 15
  };
  constexpr int kPointerUpdate = 0x03;
  const int mode = word & kLowNibble;
  if (word < 0x9400) {
    bool store = (word & kStoreBit) != 0;
    if (mode == Direct) {
      return {store ? Sts : Lds, destination, 0, 0, kTransferClocks};
    }
    if (mode == Stack) {
      return {store ? Push : Pop, destination, 0, 0, kTransferClocks};
    }
    if (!store && (mode == Program || mode == ProgramPlus)) {
      return {Lpm, destination, kZ, mode == ProgramPlus ? kPostIncrement : 0, kLpmClocks};
    }
    if (mode == X || mode == ZPlus || mode == MinusZ || mode == YPlus || mode == MinusY || mode == XPlus ||
        mode == MinusX) {
      int pointer = kZ;
      if (mode >= X) {
        pointer = kX;
      } else if (mode >= YPlus) {
        pointer = kY;
      }
      return {store ? St : Ld, destination, pointer, -(mode & kPointerUpdate), kTransferClocks};
    }
  } else {
    // The two low opcode bits distinguish the long jump and call forms.
    constexpr int kLongJump = 0x0c;
    constexpr int kLongCall = 0x0e;
    if (mode >= kLongJump) {
      return {mode >= kLongCall ? Call : Jmp, 0, 0, 0, mode >= kLongCall ? kAbsoluteCallClocks : kAbsoluteJumpClocks};
    }
    if ((word & kStatusOpcodeMask) == kStatusOpcode) {
      return {(word & kClearStatus) != 0 ? Bclr : Bset, 0, destination & kShortRegister, 0, kSingleClock};
    }
    switch (word) {
    case 0x9409:
      return {Ijmp, 0, 0, 0, kJumpClocks};
    case 0x9509:
      return {Icall, 0, 0, 0, kCallClocks};
    case 0x9508:
      return {Ret, 0, 0, 0, kReturnClocks};
    case 0x9518:
      return {Reti, 0, 0, 0, kReturnClocks};
    case 0x9588:
      return {Sleep, 0, 0, 0, kSingleClock};
    case 0x9598:
      return {Break, 0, 0, 0, kSingleClock};
    case 0x95a8:
      return {Wdr, 0, 0, 0, kSingleClock};
    case 0x95c8:
      return {Lpm, 0, kZ, 0, kLpmClocks};
    case 0x95e8:
      return {Spm, 0, 0, 0, kSpmClocks};
    default:
      break;
    }
    constexpr AvrOp kUnary[] = {Com, Neg, Swap, Inc, Invalid, Asr, Lsr, Ror, Invalid, Invalid, Dec, Invalid};
    return {kUnary[mode], destination, 0, 0, kSingleClock};
  }
  return {Invalid, 0, 0, 0, kSingleClock};
}

bool initialise_instructions(std::array<AvrInstruction, kOpcodeCount>& table) {
  for (int opcode = 0; opcode < kOpcodeCount; ++opcode) {
    table[opcode] = decode(opcode);
  }
  return true;
}

} // namespace

const std::array<AvrInstruction, kOpcodeCount>& avr_instructions() {
  static std::array<AvrInstruction, kOpcodeCount> table{};
  // The table lives in static storage to avoid a large object on the stack.
  static const bool kReady = initialise_instructions(table);
  static_cast<void>(kReady);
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

  const auto& instruction = avr_instructions()[opcode];
  const AvrOp operation = instruction.operation_;
  const int destination = instruction.destination_;
  const int source = instruction.source_;
  const int value = instruction.operand_;
  std::string text = kNames[static_cast<int>(operation)];
  switch (operation) {
  case Invalid:
    return {std::format(".word 0x{:04X}", opcode), kWordBytes};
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
    text += std::format(" r{}, r{}", destination, source);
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
    text += std::format(" r{}, 0x{:02X}", destination, value);
    break;
  case Out:
    text += std::format(" 0x{:02X}, r{}", value, destination);
    break;
  case Lds:
    text += std::format(" r{}, 0x{:04X}", destination, next);
    break;
  case Sts:
    text += std::format(" 0x{:04X}, r{}", next, destination);
    break;
  case Ld:
  case St:
  case Lpm: {
    std::string pointer = "Z";
    if (source == kX) {
      pointer = "X";
    } else if (source == kY) {
      pointer = "Y";
    }
    if (value == kPreDecrement) {
      pointer = "-" + pointer;
    }
    if (value == kPostIncrement) {
      pointer += "+";
    }
    if (value > 0) {
      text += "D";
      pointer += "+" + std::to_string(value);
    }
    text +=
        operation == St ? std::format(" {}, r{}", pointer, destination) : std::format(" r{}, {}", destination, pointer);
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
    text += " r" + std::to_string(destination);
    break;
  case Bclr:
  case Bset:
    text += " " + std::to_string(source);
    break;
  case Cbi:
  case Sbi:
  case Sbic:
  case Sbis:
    text += std::format(" 0x{:02X}, {}", destination, source);
    break;
  case Bld:
  case Bst:
  case Sbrc:
  case Sbrs:
    text += std::format(" r{}, {}", destination, source);
    break;

  // The debugger lists byte addresses, including branch destinations.
  case Call:
  case Jmp:
    text += std::format(" 0x{:04X}", next * kWordBytes & kFlashAddress);
    break;
  case Brbs:
  case Brbc:
    text += " " + std::to_string(source) + ",";
    [[fallthrough]];
  case Rjmp:
  case Rcall:
    text += std::format(" 0x{:04X}", (address + kWordBytes + value * kWordBytes) & kFlashAddress);
    break;
  default:
    break;
  }
  return {text, instruction.wide() ? 2 * kWordBytes : kWordBytes};
}

} // namespace vitrine::devices
