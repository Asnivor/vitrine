// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/b6000/b6000_disassembler.h"

#include <array>
#include <cstddef>

namespace vitrine::devices {
namespace {

std::string with(const char* name, int value) { return std::string(name) + " " + std::to_string(value); }
std::string with(const char* name, int first, const char* second) { return with(name, first) + "," + second; }

// The instructions without an operand; an empty string for the others.
std::string plain(B6000Model model, std::uint8_t opcode) {
  const bool b6100 = model == B6000Model::B6100;
  switch (opcode) {
  case 0x00:
    return "NOP";
  case 0x01:
    return "TC";
  case 0x02:
    return "TKB";
  case 0x03:
    return "TKBS";
  case 0x0C:
    return b6100 ? "SC" : "?";
  case 0x0D:
    return b6100 ? "RSC" : "?";
  case 0x39:
    return b6100 ? "" : "RSC";
  case 0x3B:
    return b6100 ? "" : "SC";
  case 0x6F:
    return "READ";
  case 0x70:
    return "ADD C";
  case 0x71:
    return "ADD C,S";
  case 0x72:
    return "ADD";
  case 0x73:
    return "ADD S";
  case 0x74:
    return "KSEG";
  case 0x76:
    return "ATBZ";
  case 0x77:
    return "ATB";
  default:
    return "";
  }
}

} // namespace

std::string disassemble_b6000(B6000Model model, std::uint8_t opcode) {
  const std::string alone = plain(model, opcode);
  if (!alone.empty()) {
    return alone;
  }
  const bool b6100 = model == B6000Model::B6100;
  const int low = opcode & 3;
  if (opcode >= 0x80) {
    constexpr std::array<char, 17> kDigits{"0123456789ABCDEF"};
    const int to = opcode & 0x3F;
    return with("TRA", (opcode >> 6) & 1) + ",$" + kDigits[static_cast<std::size_t>(to >> 4)] +
           kDigits[static_cast<std::size_t>(to & 0x0F)];
  }
  if ((opcode & 0xF0) == 0x40) {
    return with("LAX", ~opcode & 0x0F);
  }
  if ((opcode & 0xF0) == 0x60) {
    return with("ADX", ~opcode & 0x0F);
  }
  if ((opcode & 0xF8) == 0x30 || (b6100 && (opcode & 0xFC) == 0x38)) {
    return with("TL", opcode & 0x0F);
  }
  switch (opcode & 0xFC) {
  case 0x04:
    return with("TDIN", low == 0 ? 4 : low);
  case 0x08:
    return with("TM", low);
  case 0x10:
    return with("SM", low);
  case 0x14:
    return with("RSM", low);
  case 0x18:
    return "RET";
  case 0x1C:
    return b6100 ? with("LB", low, "11") : "?";
  case 0x20:
    return with("LB", low, "7");
  case 0x24:
    return with("LB", low, "10");
  case 0x28:
    return with("LB", low, "9");
  case 0x2C:
    return with("LB", low, "8");
  case 0x3C:
    return with("LB", low, "0");
  case 0x50:
    return with("LDA", low);
  case 0x54:
    return with("EXC", low, "+1");
  case 0x58:
    return with("EXC", low, "0");
  case 0x5C:
    return with("EXC", low, "-1");
  case 0x78:
    return "COMP";
  case 0x7C:
    return "TAM";
  default:
    return "?";
  }
}

} // namespace vitrine::devices
