// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/mn1400/mn1400_disassembler.h"

#include <array>
#include <cstddef>
#include <format>

namespace vitrine::devices {

std::string disassemble_mn1400(std::uint16_t address, std::uint8_t opcode, std::uint8_t argument) {
  constexpr std::array<const char*, 0x30> kPlain = {
      "NOP",  "TAX",  "TYA",  "TAY",  "AND", "OR",   "XOR", "A",   "CPL", "C",   "ST",  "STIC",
      "STDC", "L",    "LIC",  "LDC",  "OTE", "OTMD", "OTD", "CCO", "INA", "INB", "RCO", "SCO",
      "TACL", "TACU", "TCAL", "TCAU", "DC",  "EC",   "SL",  "RET", "LD",  "LD",  "LD",  "LD",
      "STD",  "STD",  "STD",  "STD",  "RC",  "RP",   "SC",  "SP",  "ICY", "DCY", "ICM", "DCM"};
  constexpr std::array<const char*, 16> kWithConstant = {"",   "",   "",   "",   "",   "LI", "LY", "ANDI",
                                                         "AI", "CI", "CY", "SM", "RM", "TB", "",   "OTIE"};
  constexpr std::array<const char*, 4> kPins = {"", "0", "1", "01"};
  constexpr std::array<const char*, 8> kFlags = {"", "Z", "C", "CZ", "P", "PZ", "PC", "PCZ"};

  const int constant = opcode & 0x0F;
  const int close = (address & 0xFF00) | argument;
  const char* const unless = (opcode & 1) != 0 ? "" : "N";
  if (opcode < 0x30) {
    const char* const name = kPlain[opcode];
    return opcode >= 0x20 && opcode < 0x28 ? std::format("{} {}", name, opcode & 3) : name;
  }
  if (opcode < 0x38) {
    return std::format("LX {}", opcode & 7);
  }
  if (opcode < 0x40) {
    return std::format("BS{}{} {:03X}", unless, kPins[static_cast<std::size_t>((opcode >> 1) & 3)], close);
  }
  if (opcode < 0x50) {
    return std::format("{} {:03X}", opcode < 0x48 ? "JMP" : "CAL", ((opcode & 7) << 8) | argument);
  }
  if (opcode >= 0xE0 && opcode < 0xF0) {
    return std::format("B{}{} {:03X}", unless, kFlags[static_cast<std::size_t>((opcode >> 1) & 7)], close);
  }
  return std::format("{} {}", kWithConstant[static_cast<std::size_t>(opcode >> 4)], constant);
}

} // namespace vitrine::devices
