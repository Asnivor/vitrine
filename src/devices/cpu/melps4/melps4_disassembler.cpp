// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/melps4/melps4_disassembler.h"

#include <format>

namespace vitrine::devices {
namespace {

// Those without a number in them; "" for what isn't one.
[[nodiscard]] const char* plain(std::uint16_t opcode) {
  switch (opcode) {
  case 0x000:
    return "NOP";
  case 0x001:
    return "BA";
  case 0x002:
    return "INY";
  case 0x003:
    return "DEY";
  case 0x004:
    return "DI";
  case 0x005:
    return "EI";
  case 0x006:
    return "RU";
  case 0x007:
    return "SU";
  case 0x009:
    return "TABE";
  case 0x00A:
    return "AM";
  case 0x00B:
    return "OSE";
  case 0x00C:
    return "TYA";
  case 0x00F:
    return "CMA";
  case 0x010:
    return "CLS";
  case 0x011:
    return "CLDS";
  case 0x013:
    return "CLD";
  case 0x014:
    return "RD";
  case 0x015:
    return "SD";
  case 0x018:
    return "RL";
  case 0x019:
    return "RR";
  case 0x01A:
    return "TEAB";
  case 0x01B:
    return "OSAB";
  case 0x01C:
    return "TBA";
  case 0x01D:
    return "TAY";
  case 0x01E:
    return "TAB";
  case 0x026:
    return "SEAM";
  case 0x02B:
    return "SZD";
  case 0x02F:
    return "SZC";
  case 0x043:
    return "AMC";
  case 0x044:
    return "RT";
  case 0x045:
    return "RTS";
  case 0x046:
    return "RTI";
  case 0x048:
    return "RC";
  case 0x049:
    return "SC";
  case 0x053:
    return "AMCS";
  case 0x057:
    return "IAK";
  case 0x081:
    return "OFA";
  case 0x082:
    return "SNZ1";
  case 0x083:
    return "SNZ2";
  case 0x084:
    return "OGA";
  case 0x085:
    return "T2AB";
  case 0x086:
    return "TVA";
  case 0x08A:
    return "TAB2";
  case 0x08C:
    return "IAF";
  default:
    return "";
  }
}

// Those with a bit's number, or a file's.
[[nodiscard]] const char* with_bit(std::uint16_t opcode) {
  switch (opcode & 0x1FC) {
  case 0x020:
    return "SZB";
  case 0x04C:
    return "SB";
  case 0x058:
    return "SZK";
  case 0x05C:
    return "RB";
  case 0x060:
    return "XAM";
  case 0x064:
    return "TAM";
  case 0x068:
    return "XAMD";
  case 0x06C:
    return "XAMI";
  default:
    return "";
  }
}

[[nodiscard]] const char* with_choice(std::uint16_t opcode) {
  switch (opcode & 0x1FE) {
  case 0x040:
    return "LCPS";
  case 0x04A:
    return "LZ";
  case 0x054:
    return "IAS";
  default:
    return "";
  }
}

} // namespace

std::string disassemble_melps4(std::uint16_t address, std::uint16_t opcode) {
  constexpr unsigned kSubroutines = 0x100; // page 2
  const unsigned number = opcode & 0xFu;
  const unsigned place = opcode & 0x7Fu;
  if (opcode >= 0x180) {
    return std::format("B {:03X}", (address & 0x780u) | place);
  }
  if (opcode >= 0x100) {
    return std::format("BM {:03X}", kSubroutines | place);
  }
  switch (opcode >> 4) {
  case 0x3:
    return std::format("SEY {}", number);
  case 0x7:
    return std::format("SP {}", number);
  case 0xA:
    return std::format("A {}", number);
  case 0xB:
    return std::format("LA {}", number);
  case 0xC:
  case 0xD:
  case 0xE:
  case 0xF:
    return std::format("LXY {},{}", opcode >> 4 & 3, number);
  default:
    break;
  }
  if (const std::string name = plain(opcode); !name.empty()) {
    return name;
  }
  if (const std::string name = with_bit(opcode); !name.empty()) {
    return std::format("{} {}", name, opcode & 3);
  }
  if (const std::string name = with_choice(opcode); !name.empty()) {
    return std::format("{} {}", name, opcode & 1);
  }
  return std::format("DW {:03X}", opcode);
}

} // namespace vitrine::devices
