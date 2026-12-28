// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/mm5799/mm5799_disassembler.h"

#include <array>
#include <cstddef>
#include <format>

namespace vitrine::devices {
namespace {

constexpr int kColumns = 4;

// The opcodes 00 to 35 that aren't about a digit of the memory, by their low digit and then the high one.
constexpr std::array<std::array<const char*, kColumns>, 6> kPlain = {{{"NOP", "DSPA", "COMP", "0TA"},
                                                                      {"HXBR", "DSPS", "AXO", "HXA"},
                                                                      {"ADD", "AD", "SUB", "TAM"},
                                                                      {"SC", "LBL", "RSC", "LDF"},
                                                                      {"TF 1", "TF 2", "TF 3", "READ"},
                                                                      {"TIR", "TKB", "BTD", "TIN"}}};
constexpr std::array<const char*, 4> kExchange = {"MTA", "EXC", "EXC-", "EXC+"};
constexpr std::array<const char*, 16> kOnBit = {"RET",   "RETS", "RSM 8", "BTA",   "TM 1",  "TM 2", "TM 4", "TM 8",
                                                "RSM 1", "SM 1", "SM 8",  "RSM 4", "RSM 2", "TC",   "SM 2", "SM 4"};

} // namespace

std::string disassemble_mm5799(std::uint8_t opcode, std::uint8_t argument) {
  const int low = opcode & 0x0F;
  const int row = (opcode >> 4) & 3;
  const int place = opcode & 0x3F;
  if (opcode >= 0xC0) {
    return std::format("GO {:02X}", place);
  }
  if (opcode >= 0x80) {
    return std::format("CALL {:02X}", place);
  }
  if (opcode >= 0x70) {
    return std::format("LM {}", low);
  }
  if (opcode >= 0x60) {
    const int to = ((~low & 0x0F) << 7) | ((argument >> 1) & 0x40) | (argument & 0x3F);
    return std::format("{} {:03X}", (argument & 0x40) == 0 ? "LGCALL" : "LG", to);
  }
  if (opcode >= 0x50) {
    return low == 0 ? "ATB" : std::format("ADX {}", low);
  }
  if (opcode >= 0x40) {
    return kOnBit[static_cast<std::size_t>(low)];
  }
  if (low >= 0x0A) {
    return std::format("LB {},{}", row, low);
  }
  if (low >= 0x06) {
    return std::format("{} {}", kExchange[static_cast<std::size_t>(low - 6)], row);
  }
  std::string text = kPlain[static_cast<std::size_t>(low)][static_cast<std::size_t>(row)];
  if (opcode == 0x13) {
    text += std::format(" {},{}", (argument >> 4) & 7, argument & 0x0F);
  } else if (opcode == 0x33) {
    text += std::format(" {:02X}", argument);
  }
  return text;
}

} // namespace vitrine::devices
