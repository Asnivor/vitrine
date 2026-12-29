// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/arm/thumb.h"

#include "devices/cpu/arm/arm32.h"

#include <array>
#include <format>

namespace vitrine::devices {
namespace {

constexpr std::array<const char*, 16> kConditions = {"EQ", "NE", "CS", "CC", "MI", "PL", "VS", "VC",
                                                     "HI", "LS", "GE", "LT", "GT", "LE", "",   "NV"};

std::string name(unsigned index) {
  switch (index) {
  case 13:
    return "SP";
  case 14:
    return "LR";
  case 15:
    return "PC";
  default:
    return std::format("R{}", index);
  }
}

// The registers of a list, in runs: "R0-R3, LR".
std::string list(unsigned registers) {
  std::string text;
  for (unsigned first = 0; first < 16; ++first) {
    if ((registers >> first & 1) == 0) {
      continue;
    }
    unsigned last = first;
    while (last < 12 && (registers >> (last + 1) & 1) != 0) {
      ++last;
    }
    text += (text.empty() ? "" : ", ") + name(first) + (last > first ? "-" + name(last) : "");
    first = last;
  }
  return "{" + text + "}";
}

std::int32_t extend(unsigned value, unsigned bits) {
  const unsigned sign = 1U << (bits - 1);
  return static_cast<std::int32_t>((value ^ sign) - sign);
}

} // namespace

std::string arm7tdmi_disassemble(std::uint32_t address, std::uint32_t instruction) {
  const std::string condition = kConditions[instruction >> 28];
  const auto field = [&](unsigned shift) { return name(instruction >> shift & 15); };
  if ((instruction & 0x0FFFFFF0) == 0x012FFF10) {
    return "BX" + condition + " " + field(0);
  }
  const bool load = (instruction & 1U << 20) != 0;
  if ((instruction & 0x0F8000F0) == 0x00800090) {
    constexpr std::array<const char*, 4> kLong = {"UMULL", "UMLAL", "SMULL", "SMLAL"};
    return std::format("{}{}{} {}, {}, {}, {}", kLong[instruction >> 21 & 3], condition, load ? "S" : "", field(12),
                       field(16), field(0), field(8));
  }
  if ((instruction & 0x0E000090) == 0x00000090 && (instruction & 0x60) != 0) {
    constexpr std::array<const char*, 4> kKinds = {"", "H", "SB", "SH"};
    const char* const sign = (instruction & 1U << 23) != 0 ? "" : "-";
    const std::string offset = (instruction & 1U << 22) != 0
                                   ? std::format("#{}&{:X}", sign, (instruction >> 4 & 0xF0) | (instruction & 15))
                                   : sign + field(0);
    const bool before = (instruction & 1U << 24) != 0;
    const std::string place = before ? "[" + field(16) + ", " + offset + "]" : "[" + field(16) + "], " + offset;
    return std::format("{}{}{} {}, {}{}", load ? "LDR" : "STR", condition, kKinds[instruction >> 5 & 3], field(12),
                       place, before && (instruction & 1U << 21) != 0 ? "!" : "");
  }
  return arm32_disassemble(address, instruction);
}

std::string thumb_disassemble(std::uint32_t address, std::uint16_t instruction, std::uint16_t next) {
  const unsigned op = instruction;
  const auto low = [&](unsigned shift) { return name(op >> shift & 7); };
  const unsigned byte = op & 0xFF;
  const unsigned five = op >> 6 & 31;
  const std::uint32_t ahead = address + 4;
  switch (op >> 13) {
  case 0: {
    constexpr std::array<const char*, 3> kShifts = {"LSL", "LSR", "ASR"};
    const unsigned kind = op >> 11 & 3;
    if (kind < kShifts.size()) {
      return std::format("{} {}, {}, #{}", kShifts[kind], low(0), low(3), kind != 0 && five == 0 ? 32 : five);
    }
    const char* const what = (op & 1U << 9) != 0 ? "SUB" : "ADD";
    const std::string third = (op & 1U << 10) != 0 ? std::format("#{}", op >> 6 & 7) : low(6);
    return std::format("{} {}, {}, {}", what, low(0), low(3), third);
  }
  case 1: {
    constexpr std::array<const char*, 4> kOperations = {"MOV", "CMP", "ADD", "SUB"};
    return std::format("{} {}, #&{:X}", kOperations[op >> 11 & 3], low(8), byte);
  }
  case 2: {
    if ((op & 0xFC00) == 0x4000) {
      constexpr std::array<const char*, 16> kOperations = {"AND", "EOR", "LSL", "LSR", "ASR", "ADC", "SBC", "ROR",
                                                           "TST", "NEG", "CMP", "CMN", "ORR", "MUL", "BIC", "MVN"};
      return std::format("{} {}, {}", kOperations[op >> 6 & 15], low(0), low(3));
    }
    if ((op & 0xFC00) == 0x4400) {
      constexpr std::array<const char*, 4> kOperations = {"ADD", "CMP", "MOV", "BX"};
      const unsigned what = op >> 8 & 3;
      const std::string source = name(op >> 3 & 15);
      return what == 3 ? "BX " + source
                       : std::format("{} {}, {}", kOperations[what], name((op & 7) | (op >> 4 & 8)), source);
    }
    if ((op & 0xF800) == 0x4800) {
      return std::format("LDR {}, [&{:08X}]", low(8), (ahead & ~3U) + byte * 4);
    }
    constexpr std::array<const char*, 8> kOperations = {"STR", "STRH", "STRB", "LDRSB", "LDR", "LDRH", "LDRB", "LDRSH"};
    return std::format("{} {}, [{}, {}]", kOperations[op >> 9 & 7], low(0), low(3), low(6));
  }
  case 3: {
    constexpr std::array<const char*, 4> kOperations = {"STR", "LDR", "STRB", "LDRB"};
    const unsigned what = op >> 11 & 3;
    return std::format("{} {}, [{}, #&{:X}]", kOperations[what], low(0), low(3), what < 2 ? five * 4 : five);
  }
  case 4: {
    const bool load = (op & 1U << 11) != 0;
    if ((op & 1U << 12) == 0) {
      return std::format("{} {}, [{}, #&{:X}]", load ? "LDRH" : "STRH", low(0), low(3), five * 2);
    }
    return std::format("{} {}, [SP, #&{:X}]", load ? "LDR" : "STR", low(8), byte * 4);
  }
  case 5: {
    if ((op & 1U << 12) == 0) {
      return std::format("ADD {}, {}, #&{:X}", low(8), (op & 1U << 11) != 0 ? "SP" : "PC", byte * 4);
    }
    if ((op & 0x0F00) == 0) {
      return std::format("{} SP, #&{:X}", (op & 0x80) != 0 ? "SUB" : "ADD", (op & 0x7F) * 4);
    }
    if ((op & 0x0600) == 0x0400) {
      const bool pop = (op & 1U << 11) != 0;
      return (pop ? "POP " : "PUSH ") + list(byte | ((op & 0x100) != 0 ? 1U << (pop ? 15 : 14) : 0));
    }
    return "Undefined";
  }
  case 6: {
    if ((op & 1U << 12) == 0) {
      return std::format("{} {}!, {}", (op & 1U << 11) != 0 ? "LDMIA" : "STMIA", low(8), list(byte));
    }
    const unsigned condition = op >> 8 & 15;
    if (condition == 15) {
      return std::format("SWI &{:02X}", byte);
    }
    return condition == 14 ? "Undefined"
                           : std::format("B{} &{:08X}", kConditions[condition],
                                         ahead + static_cast<std::uint32_t>(extend(byte, 8) * 2));
  }
  default: {
    const unsigned offset = op & 0x7FF;
    switch (op >> 11 & 3) {
    case 0:
      return std::format("B &{:08X}", ahead + static_cast<std::uint32_t>(extend(offset, 11) * 2));
    case 2:
      if ((next & 0xF800) == 0xF800) {
        return std::format("BL &{:08X}",
                           ahead + static_cast<std::uint32_t>(extend(offset, 11) * 4096) + (next & 0x7FFU) * 2);
      }
      return "BL (first half)";
    case 3:
      return "BL (second half)";
    default:
      return "Undefined";
    }
  }
  }
}

} // namespace vitrine::devices
