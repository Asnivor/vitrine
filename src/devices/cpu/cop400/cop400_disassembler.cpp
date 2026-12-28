// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/cop400/cop400_disassembler.h"

#include <array>
#include <cstddef>
#include <format>

namespace vitrine::devices {
namespace {

constexpr std::array<const char*, 16> k4x = {"COMP", "SKT",   "RMB 2", "RMB 3", "NOP",   "RMB 1", "SMB 2", "SMB 1",
                                             "RET",  "RETSK", "ADT",   "SMB 3", "RMB 0", "SMB 0", "CBA",   "XAS"};

std::string low_opcode(std::uint8_t opcode) {
  switch (opcode) {
  case 0x00:
    return "CLRA";
  case 0x01:
    return "SKMBZ 0";
  case 0x02:
    return "XOR";
  case 0x03:
    return "SKMBZ 2";
  case 0x10:
    return "CASC";
  case 0x11:
    return "SKMBZ 1";
  case 0x12:
    return "XABR";
  case 0x13:
    return "SKMBZ 3";
  case 0x20:
    return "SKC";
  case 0x21:
    return "SKE";
  case 0x22:
    return "SC";
  case 0x30:
    return "ASC";
  case 0x31:
    return "ADD";
  case 0x32:
    return "RC";
  default:
    break;
  }
  const int row = opcode >> 4;
  if ((opcode & 0x08) != 0) {
    return std::format("LBI {},{}", row, (opcode + 1) & 0x0F);
  }
  constexpr std::array<const char*, 4> kExchanges = {"XIS", "LD", "X", "XDS"};
  return std::format("{} {}", kExchanges[opcode & 0x03], row);
}

std::string after_33(std::uint8_t byte) {
  if ((byte & 0x80) != 0) {
    return std::format("LBI {},{}", (byte >> 4) & 0x07, byte & 0x0F);
  }
  if ((byte & 0xF0) == 0x50) {
    return std::format("OGI {}", byte & 0x0F);
  }
  if ((byte & 0xF0) == 0x60) {
    return std::format("LEI {}", byte & 0x0F);
  }
  switch (byte) {
  case 0x01:
    return "SKGBZ 0";
  case 0x11:
    return "SKGBZ 1";
  case 0x03:
    return "SKGBZ 2";
  case 0x13:
    return "SKGBZ 3";
  case 0x21:
    return "SKGZ";
  case 0x28:
    return "ININ";
  case 0x29:
    return "INIL";
  case 0x2A:
    return "ING";
  case 0x2C:
    return "CQMA";
  case 0x2E:
    return "INL";
  case 0x3A:
    return "OMG";
  case 0x3C:
    return "CAMQ";
  case 0x3E:
    return "OBD";
  default:
    return std::format("DB &33,&{:02X}", byte);
  }
}

} // namespace

Cop400Instruction disassemble_cop420(std::span<const std::uint8_t> rom, std::uint16_t address) {
  const auto at = [&](std::size_t index) { return index < rom.size() ? rom[index] : std::uint8_t{0}; };
  const std::uint8_t opcode = at(address);
  const std::uint8_t second = at(address + std::size_t{1});
  // the jumps reach as far as the ROM goes: 1 KB in the COP420, 512 bytes and 2 KB in its relatives
  const int last = rom.size() > 0x400 ? 0x7FF : 0x3FF;
  const int next = (address + 1) & last;
  if (opcode == 0xBF) {
    return {"LQID", 1};
  }
  if (opcode == 0xFF) {
    return {"JID", 1};
  }
  if ((opcode & 0x80) != 0) {
    const int page = next >> 6;
    if (page == 2 || page == 3) {
      return {std::format("JP &{:03X}", (next & 0x780) | (opcode & 0x7F)), 1};
    }
    if ((opcode & 0x40) != 0) {
      return {std::format("JP &{:03X}", (next & 0x7C0) | (opcode & 0x3F)), 1};
    }
    return {std::format("JSRP &{:03X}", 0x80 | (opcode & 0x3F)), 1};
  }
  switch (opcode >> 4) {
  case 4:
    return {k4x[opcode & 0x0F], 1};
  case 5:
    return {opcode == 0x50 ? "CAB" : std::format("AISC {}", opcode & 0x0F), 1};
  case 6:
    return {std::format("{} &{:03X}", (opcode & 0x08) != 0 ? "JSR" : "JMP", (((opcode & 0x07) << 8) | second) & last), 2};
  case 7:
    return {std::format("STII {}", opcode & 0x0F), 1};
  default:
    break;
  }
  if (opcode == 0x23) {
    return {std::format("{} {},{}", (second & 0x80) != 0 ? "XAD" : "LDD", (second >> 4) & 0x07, second & 0x0F), 2};
  }
  if (opcode == 0x33) {
    return {after_33(second), 2};
  }
  return {low_opcode(opcode), 1};
}

} // namespace vitrine::devices
