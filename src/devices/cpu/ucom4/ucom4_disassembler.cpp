// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/ucom4/ucom4_disassembler.h"

#include <array>
#include <cstddef>
#include <string_view>

namespace vitrine::devices {
namespace {

// Rows 0, 1, 3 (its first four) and 4: an empty name isn't an instruction.
constexpr std::array<std::string_view, 16> kRow0 = {"NOP", "DI",  "S",   "TIT", "TC", "TTM", "DAA", "TAL",
                                                    "AD",  "ADS", "DAS", "CLC", "CM", "INC", "OP",  "DEC"};
constexpr std::array<std::string_view, 16> kRow1 = {"CMA", "CIA", "TLA", "DED", "STM", "LDI", "CLI", "CI",
                                                    "EXL", "ADC", "XC",  "STC", "",    "INM", "OCD", "DEM"};
constexpr std::array<std::string_view, 4> kRow3 = {"RAR", "EI", "IP", "IND"};
constexpr std::array<std::string_view, 16> kRow4 = {"IA", "JPA", "TAZ", "TAW", "OE",  "",    "TLY", "THX",
                                                    "RT", "RTS", "XAZ", "XAW", "XLS", "XHR", "XLY", "XHX"};
// Rows 2, 3, 5, 6 and 7 by fours, with a number of two bits.
constexpr std::array<std::string_view, 4> kBits2 = {"FBF", "TAB", "XM", "XMD"};
constexpr std::array<std::string_view, 4> kBits3 = {"", "CMB", "LM", "XMI"};
constexpr std::array<std::string_view, 4> kBits5 = {"TPB", "TPA", "TMB", "FBT"};
constexpr std::array<std::string_view, 4> kBits6 = {"RPB", "REB", "RMB", "RFB"};
constexpr std::array<std::string_view, 4> kBits7 = {"SPB", "SEB", "SMB", "SFB"};

[[nodiscard]] std::string with(std::string_view name, unsigned value, int digits) {
  std::string text = std::string(name) + " $";
  for (int digit = digits - 1; digit >= 0; --digit) {
    text += "0123456789ABCDEF"[value >> (4 * digit) & 0xF];
  }
  return text;
}
[[nodiscard]] std::string with_bit(const std::array<std::string_view, 4>& names, std::uint8_t opcode) {
  std::string name(names[opcode >> 2 & 3]);
  const unsigned number = opcode & 3u;
  if (number == 0 && (name == "XM" || name == "XMD" || name == "XMI" || name == "LM")) { // without a change of file
    std::erase(name, 'M');
    return name;
  }
  return name + " " + std::to_string(number);
}

} // namespace

Ucom4Instruction disassemble_ucom4(std::uint16_t address, std::uint8_t opcode, std::uint8_t operand) {
  const auto low = static_cast<std::size_t>(opcode & 0xF);
  const unsigned place = opcode & 0x3Fu;
  std::string_view name;
  switch (opcode >> 4) {
  case 0x0:
    name = kRow0[low];
    break;
  case 0x1:
    name = kRow1[low];
    if (name == "STM") {
      return {with(name, operand & 0x3Fu, 2), 2};
    }
    if (name == "CLI" || name == "CI") {
      return {with(name, operand & 0xFu, 1), 2};
    }
    if (name == "LDI" || name == "OCD") {
      return {with(name, operand, 2), 2};
    }
    break;
  case 0x2:
    return {with_bit(kBits2, opcode), 1};
  case 0x3:
    if (low >= kRow3.size()) {
      return {with_bit(kBits3, opcode), 1};
    }
    name = kRow3[low];
    break;
  case 0x4:
    name = kRow4[low];
    break;
  case 0x5:
    return {with_bit(kBits5, opcode), 1};
  case 0x6:
    return {with_bit(kBits6, opcode), 1};
  case 0x7:
    return {with_bit(kBits7, opcode), 1};
  case 0x8:
    return {with("LDZ", opcode & 0xFu, 1), 1};
  case 0x9:
    return {low == 0 ? "CLA" : with("LI", opcode & 0xFu, 1), 1};
  case 0xA:
    return {with(low < 8 ? "JMP" : "CAL", (opcode & 7u) << 8 | operand, 3), 2};
  case 0xB:
    return {with("CZP", (opcode & 0xFu) << 2, 2), 1};
  default: // in the page of the instruction that follows, whose upper three bits don't change
    return {with("JCP", (address & 0x700u) | ((address + 1u) & 0xC0u) | place, 3), 1};
  }
  return {name.empty() ? "?" : std::string(name), 1};
}

} // namespace vitrine::devices
