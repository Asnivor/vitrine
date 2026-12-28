// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/mb88xx/mb88xx_disassembler.h"

#include <array>
#include <format>

namespace vitrine::devices {

Mb88xxInstruction disassemble_mb88xx(std::uint16_t address, std::uint8_t opcode, std::uint8_t operand) {
  constexpr std::array<const char*, 0x30> kNames = {
      "NOP",  "OUTO", "OUTP", "OUTR", "TAY",  "TATH", "TATL", "TAS", "ICY",  "ICM",  "STIC", "X",
      "ROL",  "L",    "ADC",  "AND",  "DAA",  "DAS",  "INK",  "INR", "TYA",  "TTHA", "TTLA", "TSA",
      "DCY",  "DCM",  "STDC", "XX",   "ROR",  "ST",   "SBC",  "OR",  "SETR", "SETC", "RSTR", "RSTC",
      "TSTR", "TSTI", "TSTV", "TSTS", "TSTC", "TSTZ", "STS",  "LS",  "RTS",  "NEG",  "C",    "EOR"};
  constexpr std::array<const char*, 3> kOnMemory = {"SBIT", "RBIT", "TBIT"};
  constexpr std::array<const char*, 4> kDirect = {"SETD", "RSTD", "TSTD", "TBA"};
  constexpr std::array<const char*, 5> kWithDigit = {"AI", "LYI", "LI", "CYI", "CI"};

  const unsigned digit = opcode & 0x0Fu;
  if (opcode < kNames.size()) {
    return {kNames[opcode]};
  }
  if (opcode < 0x3C) {
    return {std::format("{} {}", kOnMemory[digit >> 2], digit & 3)};
  }
  switch (opcode) {
  case 0x3C:
    return {"RTI"};
  case 0x3D:
    return {std::format("JPA {:03X}", (operand & 0x1Fu) << 6), 2};
  case 0x3E:
    return {std::format("EN {:02X}", operand), 2};
  case 0x3F:
    return {std::format("DIS {:02X}", operand), 2};
  default:
    break;
  }
  if (opcode < 0x50) {
    return {std::format("{} {}", kDirect[digit >> 2], digit & 3)};
  }
  if (opcode < 0x60) {
    return {std::format("{} {}", digit < 4 ? "XD" : digit < 8 ? "XYD" : "LXI", digit < 4 ? digit : digit & 7)};
  }
  if (opcode < 0x70) {
    return {std::format("{} {:03X}", digit < 8 ? "CALL" : "JPL", (digit & 7) << 8 | operand), 2};
  }
  if (opcode < 0xC0) {
    return {std::format("{} {}", kWithDigit[(opcode >> 4) - std::size_t{7}], digit)};
  }
  return {std::format("JMP {:03X}", (address & 0x7C0u) | (opcode & 0x3Fu))};
}

} // namespace vitrine::devices
