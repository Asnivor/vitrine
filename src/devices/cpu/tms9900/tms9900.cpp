// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/tms9900/tms9900.h"

#include <bit>
#include <format>

namespace vitrine::devices {

void Tms9900State::sync_state(emu::StateArchive& archive) {
  archive.section("tms9900", 1, [&] {
    archive.sync("wp", workspace_pointer_);
    archive.sync("pc", program_counter_);
    archive.sync("st", status_);
    archive.sync("idle", idle_);
    archive.sync("inhibit", inhibit_);
  });
}

Tms9900State::Opcode Tms9900State::decode(std::uint16_t instruction) {
  // The nine formats in section 3.5 share five widths of opcode field.
  if (instruction >= kSzc) {
    return static_cast<Opcode>(instruction & 0xf000);
  }
  if (instruction >= kCoc) {
    return static_cast<Opcode>(instruction & 0xfc00);
  }
  if (instruction >= kJmp || (instruction >= kSra && instruction < 0x0c00)) {
    return static_cast<Opcode>(instruction & 0xff00);
  }
  if (instruction >= kBlwp && instruction < kAbs + 64) {
    return static_cast<Opcode>(instruction & 0xffc0);
  }
  if (instruction >= kLi && instruction < kBlwp && (instruction & 0xffe0) != 0x0320) {
    return static_cast<Opcode>(instruction & 0xffe0);
  }
  return kIllegal;
}

void Tms9900State::flag(int mask, bool value) {
  status_ = static_cast<std::uint16_t>(value ? status_ | mask : status_ & ~mask);
}

void Tms9900State::compare(int left, int right, bool byte) {
  const int sign = byte ? 0x80 : 0x8000;
  left &= 2 * sign - 1;
  right &= 2 * sign - 1;
  flag(kStatusLogicalGreater, left > right);
  flag(kStatusArithmeticGreater, (left ^ sign) > (right ^ sign));
  flag(kStatusEqual, left == right);
  if (byte) {
    // CB tests the source byte for odd parity (TI status register table).
    flag(kStatusParity, (std::popcount(static_cast<unsigned>(left)) & 1) != 0);
  }
}

int Tms9900State::arithmetic(int left, int right, bool subtract, bool byte) {
  const int sign = byte ? 0x80 : 0x8000;
  const int result = subtract ? left - right : left + right;
  flag(kStatusCarry, subtract ? left >= right : result >= 2 * sign);
  flag(kStatusOverflow, ((left ^ result) & (subtract ? left ^ right : ~(left ^ right)) & sign) != 0);
  return result & (2 * sign - 1);
}

bool Tms9900State::jump(Opcode opcode) const {
  const bool equal = (status_ & kStatusEqual) != 0;
  const bool higher = (status_ & kStatusLogicalGreater) != 0;
  const bool greater = (status_ & kStatusArithmeticGreater) != 0;
  switch (opcode) {
  case kJmp:
    return true;
  case kJlt:
    return !greater && !equal;
  case kJle:
    return !higher || equal;
  case kJeq:
    return equal;
  case kJhe:
    return higher || equal;
  case kJgt:
    return greater;
  case kJne:
    return !equal;
  case kJnc:
    return (status_ & kStatusCarry) == 0;
  case kJoc:
    return (status_ & kStatusCarry) != 0;
  case kJno:
    return (status_ & kStatusOverflow) == 0;
  case kJl:
    return !higher && !equal;
  case kJh:
    return higher && !equal;
  case kJop:
    return (status_ & kStatusParity) != 0;
  default:
    return false;
  }
}

std::string Tms9900State::disassemble(std::uint16_t address, std::uint16_t instruction, std::uint16_t first,
                                      std::uint16_t second, int& length) {
  length = 2;
  const auto opcode = decode(instruction);
  std::string mnemonic;
  switch (opcode) {
  case kLi:
    mnemonic = "LI";
    break;
  case kAi:
    mnemonic = "AI";
    break;
  case kAndi:
    mnemonic = "ANDI";
    break;
  case kOri:
    mnemonic = "ORI";
    break;
  case kCi:
    mnemonic = "CI";
    break;
  case kStwp:
    mnemonic = "STWP";
    break;
  case kStst:
    mnemonic = "STST";
    break;
  case kLwpi:
    mnemonic = "LWPI";
    break;
  case kLimi:
    mnemonic = "LIMI";
    break;
  case kIdle:
    mnemonic = "IDLE";
    break;
  case kRset:
    mnemonic = "RSET";
    break;
  case kRtwp:
    mnemonic = "RTWP";
    break;
  case kCkon:
    mnemonic = "CKON";
    break;
  case kCkof:
    mnemonic = "CKOF";
    break;
  case kLrex:
    mnemonic = "LREX";
    break;
  case kBlwp:
    mnemonic = "BLWP";
    break;
  case kB:
    mnemonic = "B";
    break;
  case kX:
    mnemonic = "X";
    break;
  case kClr:
    mnemonic = "CLR";
    break;
  case kNeg:
    mnemonic = "NEG";
    break;
  case kInv:
    mnemonic = "INV";
    break;
  case kInc:
    mnemonic = "INC";
    break;
  case kInct:
    mnemonic = "INCT";
    break;
  case kDec:
    mnemonic = "DEC";
    break;
  case kDect:
    mnemonic = "DECT";
    break;
  case kBl:
    mnemonic = "BL";
    break;
  case kSwpb:
    mnemonic = "SWPB";
    break;
  case kSeto:
    mnemonic = "SETO";
    break;
  case kAbs:
    mnemonic = "ABS";
    break;
  case kSra:
    mnemonic = "SRA";
    break;
  case kSrl:
    mnemonic = "SRL";
    break;
  case kSla:
    mnemonic = "SLA";
    break;
  case kSrc:
    mnemonic = "SRC";
    break;
  case kJmp:
    mnemonic = "JMP";
    break;
  case kJlt:
    mnemonic = "JLT";
    break;
  case kJle:
    mnemonic = "JLE";
    break;
  case kJeq:
    mnemonic = "JEQ";
    break;
  case kJhe:
    mnemonic = "JHE";
    break;
  case kJgt:
    mnemonic = "JGT";
    break;
  case kJne:
    mnemonic = "JNE";
    break;
  case kJnc:
    mnemonic = "JNC";
    break;
  case kJoc:
    mnemonic = "JOC";
    break;
  case kJno:
    mnemonic = "JNO";
    break;
  case kJl:
    mnemonic = "JL";
    break;
  case kJh:
    mnemonic = "JH";
    break;
  case kJop:
    mnemonic = "JOP";
    break;
  case kSbo:
    mnemonic = "SBO";
    break;
  case kSbz:
    mnemonic = "SBZ";
    break;
  case kTb:
    mnemonic = "TB";
    break;
  case kCoc:
    mnemonic = "COC";
    break;
  case kCzc:
    mnemonic = "CZC";
    break;
  case kXor:
    mnemonic = "XOR";
    break;
  case kXop:
    mnemonic = "XOP";
    break;
  case kLdcr:
    mnemonic = "LDCR";
    break;
  case kStcr:
    mnemonic = "STCR";
    break;
  case kMpy:
    mnemonic = "MPY";
    break;
  case kDiv:
    mnemonic = "DIV";
    break;
  case kSzc:
    mnemonic = "SZC";
    break;
  case kSzcb:
    mnemonic = "SZCB";
    break;
  case kS:
    mnemonic = "S";
    break;
  case kSb:
    mnemonic = "SB";
    break;
  case kC:
    mnemonic = "C";
    break;
  case kCb:
    mnemonic = "CB";
    break;
  case kA:
    mnemonic = "A";
    break;
  case kAb:
    mnemonic = "AB";
    break;
  case kMov:
    mnemonic = "MOV";
    break;
  case kMovb:
    mnemonic = "MOVB";
    break;
  case kSoc:
    mnemonic = "SOC";
    break;
  case kSocb:
    mnemonic = "SOCB";
    break;
  default:
    return std::format("DATA >{:04X}", instruction);
  }
  const auto immediate = [&] {
    length += 2;
    return std::format(">{:04X}", length == 4 ? first : second);
  };
  const auto operand_text = [&](int field) {
    const int number = field & 15;
    const auto reg = std::format("R{}", number);
    switch ((field >> 4) & 3) {
    case kIndirect:
      return "*" + reg;
    case kIndexed:
      return "@" + immediate() + (number == 0 ? "" : "(" + reg + ")");
    case kAutoIncrement:
      return "*" + reg + "+";
    default:
      return reg;
    }
  };
  const int number = instruction & 15;
  if (opcode >= kCoc) {
    mnemonic += " " + operand_text(instruction) + ",";
    const int field = instruction >> 6;
    if (opcode >= kSzc) {
      return mnemonic + operand_text(field);
    }
    const int count = field & 15;
    if (opcode == kXop) {
      return mnemonic + std::to_string(count);
    }
    if (opcode == kLdcr || opcode == kStcr) {
      return mnemonic + std::to_string(count == 0 ? 16 : count);
    }
    return mnemonic + operand_text(count);
  }
  const int displacement = static_cast<std::int8_t>(instruction);
  if (opcode >= kSbo) {
    return mnemonic + " " + std::to_string(displacement);
  }
  if (opcode >= kJmp) {
    return mnemonic + std::format(" >{:04X}", static_cast<std::uint16_t>(address + 2 + 2 * displacement));
  }
  if (opcode >= kSra) {
    return mnemonic + std::format(" R{},{}", number, (instruction >> 4) & 15);
  }
  if (opcode >= kBlwp) {
    return mnemonic + " " + operand_text(instruction);
  }
  if (opcode >= kIdle) {
    return mnemonic;
  }
  if (opcode >= kLwpi) {
    return mnemonic + " " + immediate();
  }
  return mnemonic + " " + operand_text(number) + (opcode <= kCi ? "," + immediate() : "");
}
} // namespace vitrine::devices
