// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/m6805/m6805_disassembler.h"

#include <array>
#include <cstddef>
#include <string_view>

namespace vitrine::devices {
namespace {

constexpr std::array<std::string_view, 16> kBranches = {"BRA",  "BRN",  "BHI", "BLS", "BCC", "BCS", "BNE", "BEQ",
                                                        "BHCC", "BHCS", "BPL", "BMI", "BMC", "BMS", "BIL", "BIH"};
constexpr std::array<std::string_view, 16> kChanges = {"NEG", "",    "",    "COM", "LSR", "",    "ROR", "ASR",
                                                       "LSL", "ROL", "DEC", "",    "INC", "TST", "",    "CLR"};
constexpr std::array<std::string_view, 16> kControls = {"RTI", "RTS", "", "SWI", "", "", "",     "",
                                                        "",    "",    "", "",    "", "", "STOP", "WAIT"};
constexpr std::array<std::string_view, 16> kInherents = {"",    "",    "",    "",    "",    "",    "", "TAX",
                                                         "CLC", "SEC", "CLI", "SEI", "RSP", "NOP", "", "TXA"};
constexpr std::array<std::string_view, 16> kOperations = {"SUB", "CMP", "SBC", "CPX", "AND", "BIT", "LDA", "STA",
                                                          "EOR", "ADC", "ORA", "ADD", "JMP", "JSR", "LDX", "STX"};

std::string hex(int value, int digits) {
  static constexpr std::string_view kDigits = "0123456789ABCDEF";
  std::string out;
  for (int shift = 4 * (digits - 1); shift >= 0; shift -= 4) {
    out += kDigits[static_cast<std::size_t>(value >> shift & 0xF)];
  }
  return out;
}

std::string padded(std::string_view name) {
  constexpr std::size_t kColumn = 5;
  std::string out(name);
  out.resize(out.size() < kColumn ? kColumn : out.size() + 1, ' ');
  return out;
}

} // namespace

M6805Disassembly disassemble_m6805(std::uint16_t address, const std::function<std::uint8_t(std::uint16_t)>& peek) {
  const auto byte = [&](int offset) { return int{peek(static_cast<std::uint16_t>(address + offset))}; };
  const auto target = [&](int offset) { // of a branch whose distance is the byte there, its last
    return hex((address + offset + 1 + static_cast<std::int8_t>(byte(offset))) & 0xFFFF, 4);
  };
  const int opcode = byte(0);
  const auto low = static_cast<std::size_t>(opcode & 15);
  const std::string bit = std::to_string(low / 2);
  const M6805Disassembly illegal = {"ILLEGAL", 1};
  const auto named = [&](std::string_view name) {
    return name.empty() ? illegal : M6805Disassembly{std::string(name), 1};
  };
  switch (opcode >> 4) {
  case 0x0:
    return {padded(low % 2 == 0 ? "BRSET" : "BRCLR") + bit + "," + hex(byte(1), 2) + "," + target(2), 3};
  case 0x1:
    return {padded(low % 2 == 0 ? "BSET" : "BCLR") + bit + "," + hex(byte(1), 2), 2};
  case 0x2:
    return {padded(kBranches[low]) + target(1), 2};
  case 0x4:
    if (low == 2) {
      return {"MUL", 1};
    }
    [[fallthrough]];
  case 0x5:
    return kChanges[low].empty() ? illegal : named(std::string(kChanges[low]) + (opcode < 0x50 ? "A" : "X"));
  case 0x3:
  case 0x6:
  case 0x7:
    if (kChanges[low].empty()) {
      return illegal;
    }
    if (opcode >= 0x70) {
      return {padded(kChanges[low]) + ",X", 1};
    }
    return {padded(kChanges[low]) + hex(byte(1), 2) + (opcode >= 0x60 ? ",X" : ""), 2};
  case 0x8:
    return named(kControls[low]);
  case 0x9:
    return named(kInherents[low]);
  default:
    break;
  }
  const std::string name = padded(kOperations[low]);
  switch (opcode >> 4) {
  case 0xA:
    if (low == 0x7 || low == 0xC || low == 0xF) {
      return illegal;
    }
    return low == 0xD ? M6805Disassembly{padded("BSR") + target(1), 2}
                      : M6805Disassembly{name + "#" + hex(byte(1), 2), 2};
  case 0xB:
    return {name + hex(byte(1), 2), 2};
  case 0xC:
    return {name + hex(byte(1) << 8 | byte(2), 4), 3};
  case 0xD:
    return {name + hex(byte(1) << 8 | byte(2), 4) + ",X", 3};
  case 0xE:
    return {name + hex(byte(1), 2) + ",X", 2};
  default:
    return {name + ",X", 1};
  }
}

} // namespace vitrine::devices
