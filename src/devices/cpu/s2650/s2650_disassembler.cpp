// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/s2650/s2650_disassembler.h"

#include <array>
#include <cstddef>

namespace vitrine::devices {
namespace {

constexpr std::array<const char*, 8> kOperations = {"LOD", "EOR", "AND", "IOR", "ADD", "SUB", "STR", "COM"};
constexpr std::array<const char*, 8> kBranches = {"BCT", "BST", "BRN", "BSN", "BCF", "BSF", "BIR", "BDR"};
constexpr std::array<const char*, 4> kConditions = {"EQ", "GT", "LT", "UN"};
// The one-byte group (10h) and the group at 14h, by the opcode's upper three bits; those whose lower two bits aren't a
// register or a condition are null.
constexpr std::array<const char*, 8> kOneByte = {nullptr, "REDC", "RRR", "REDD", nullptr, "WRTC", "RRL", "WRTD"};
constexpr std::array<const char*, 8> kTwoBytes = {"RETC", "RETE", "REDE", nullptr, "DAR", nullptr, "WRTE", "TMI"};
constexpr std::array<const char*, 4> kStatus = {"CPSU", "CPSL", "PPSU", "PPSL"};

std::string hex(unsigned value, int digits) {
  static constexpr char kDigits[] = "0123456789ABCDEF";
  std::string out(static_cast<std::size_t>(digits), '0');
  for (int index = digits - 1; index >= 0; --index) {
    out[static_cast<std::size_t>(index)] = kDigits[value & 0xF];
    value >>= 4;
  }
  return out + "h";
}

unsigned in_page(unsigned page_of, unsigned address) { return (page_of & 0x6000) | (address & 0x1FFF); }

} // namespace

S2650Disassembly disassemble_s2650(std::uint16_t address, const std::function<std::uint8_t(std::uint16_t)>& read) {
  const std::uint8_t opcode = read(address);
  const std::size_t upper = opcode >> 5;
  const std::size_t lower = opcode & 3;
  const std::string reg = std::string("R") + static_cast<char>('0' + lower);
  const S2650Disassembly unknown = {"DB " + hex(opcode, 2), 1};
  const auto operand = [&](unsigned offset) -> unsigned {
    return read(static_cast<std::uint16_t>(in_page(address, address + offset)));
  };
  const auto star = [&] { return std::string((operand(1) & 0x80) != 0 ? "*" : ""); };
  const auto relative = [&](unsigned base) {
    const unsigned offset = (operand(1) & 0x7F) | ((operand(1) & 0x40) != 0 ? 0xFF80u : 0u);
    return star() + hex(in_page(base, base + offset), 4);
  };
  const auto immediate = [&] { return hex(operand(1), 2); };

  switch ((opcode >> 2) & 7) {
  case 0:
    if (opcode == 0x40) {
      return {"HALT", 1};
    }
    if (opcode == 0xC0) {
      return {"NOP", 1};
    }
    return {std::string(kOperations[upper]) + "Z," + reg, 1};
  case 1:
    return upper == 6 ? unknown : S2650Disassembly{std::string(kOperations[upper]) + "I," + reg + " " + immediate(), 2};
  case 2:
    return {std::string(kOperations[upper]) + "R," + reg + " " + relative(address + 2u), 2};
  case 3: {
    const std::string target = star() + hex(in_page(address, (operand(1) << 8) | operand(2)), 4);
    const unsigned mode = (operand(1) >> 5) & 3;
    const std::string name = std::string(kOperations[upper]) + "A,";
    if (mode == 0) {
      return {name + reg + " " + target, 3};
    }
    return {name + "R0 " + target + "," + reg + (mode == 1 ? "+" : mode == 2 ? "-" : ""), 3};
  }
  case 4:
    if (kOneByte[upper] != nullptr) {
      return {std::string(kOneByte[upper]) + "," + reg, 1};
    }
    if (lower < 2) {
      return unknown;
    }
    return {std::string(upper == 0 ? "SPS" : "LPS") + (lower == 2 ? "U" : "L"), 1};
  case 5:
    if (upper < 2) {
      return {std::string(kTwoBytes[upper]) + "," + kConditions[lower], 1};
    }
    if (upper == 3) {
      return {std::string(kStatus[lower]) + " " + immediate(), 2};
    }
    if (upper == 4) {
      return {"DAR," + reg, 1};
    }
    if (upper == 5) {
      return lower < 2 ? S2650Disassembly{std::string(lower == 0 ? "TPSU " : "TPSL ") + immediate(), 2} : unknown;
    }
    return {std::string(kTwoBytes[upper]) + "," + reg + " " + immediate(), 2};
  default: {
    const bool absolute = (opcode & 4) != 0;
    const std::string target =
        absolute ? star() + hex(((operand(1) & 0x7F) << 8) | operand(2), 4) : relative(address + 2u);
    const int length = absolute ? 3 : 2;
    if (lower == 3 && (upper == 4 || upper == 5)) {
      if (absolute) {
        return {(upper == 4 ? "BXA " : "BSXA ") + target + ",R3", length};
      }
      return {(upper == 4 ? "ZBRR " : "ZBSR ") + relative(0), length};
    }
    const bool conditional = upper < 2 || upper == 4 || upper == 5;
    return {std::string(kBranches[upper]) + (absolute ? "A," : "R,") +
                (conditional ? kConditions[lower] : reg.c_str()) + " " + target,
            length};
  }
  }
}

} // namespace vitrine::devices
