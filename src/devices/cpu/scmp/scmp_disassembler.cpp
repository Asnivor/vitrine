// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/scmp/scmp_disassembler.h"

#include <array>
#include <cstddef>

namespace vitrine::devices {
namespace {

constexpr std::array<const char*, 8> kMemory = {"LD", "ST", "AND", "OR", "XOR", "DAD", "ADD", "CAD"};
constexpr std::array<const char*, 8> kImmediate = {"LDI", nullptr, "ANI", "ORI", "XRI", "DAI", "ADI", "CAI"};
constexpr std::array<const char*, 8> kExtension = {"LDE", nullptr, "ANE", "ORE", "XRE", "DAE", "ADE", "CAE"};
constexpr std::array<const char*, 4> kJumps = {"JMP", "JP", "JZ", "JNZ"};
constexpr std::array<const char*, 9> kControl = {"HALT", "XAE", "CCL", "SCL", "DINT", "IEN", "CSA", "CAS", "NOP"};
constexpr std::array<const char*, 4> kShifts = {"SR", "SRL", "RR", "RRL"};

std::string hex(unsigned value, int digits) {
  static constexpr char kDigits[] = "0123456789ABCDEF";
  std::string out(static_cast<std::size_t>(digits), '0');
  for (int index = digits - 1; index >= 0; --index) {
    out[static_cast<std::size_t>(index)] = kDigits[value & 0xF];
    value >>= 4;
  }
  return out + "h";
}

std::string pointer(std::uint8_t opcode) { return std::string("P") + static_cast<char>('0' + (opcode & 3)); }

// Where an operand points: an address for those relative to the program counter, else "displacement(pointer)". The
// destination of a jump is one further on, because the counter is stepped before each fetch.
std::string place(std::uint16_t address, std::uint8_t opcode, std::uint8_t displacement, bool jump) {
  constexpr std::uint8_t kDisplacementE = 0x80;
  if (displacement == kDisplacementE && !jump) {
    return "E(" + pointer(opcode) + ")";
  }
  const int offset = static_cast<std::int8_t>(displacement);
  if ((opcode & 3) == 0) {
    const int target = address + 1 + offset + (jump ? 1 : 0);
    return hex(static_cast<unsigned>((address & 0xF000) | (target & 0x0FFF)), 4);
  }
  return std::to_string(offset) + "(" + pointer(opcode) + ")";
}

} // namespace

ScmpDisassembly disassemble_scmp(std::uint16_t address, const std::function<std::uint8_t(std::uint16_t)>& read) {
  const std::uint8_t opcode = read(address);
  const std::size_t operation = (opcode >> 3) & 7;
  const ScmpDisassembly unknown = {"DB " + hex(opcode, 2), 1};
  if ((opcode & 0x80) != 0) {
    const auto next = static_cast<std::uint16_t>((address & 0xF000) | ((address + 1) & 0x0FFF));
    const std::uint8_t operand = read(next);
    if (opcode >= 0xC0) {
      if ((opcode & 7) == 4) {
        return kImmediate[operation] != nullptr
                   ? ScmpDisassembly{std::string(kImmediate[operation]) + " " + hex(operand, 2), 2}
                   : unknown;
      }
      const char* indexed = (opcode & 4) != 0 ? " @" : " ";
      return {kMemory[operation] + (indexed + place(address, opcode, operand, false)), 2};
    }
    if ((opcode & 0xF0) == 0x90) {
      return {std::string(kJumps[(opcode >> 2) & 3]) + " " + place(address, opcode, operand, true), 2};
    }
    if ((opcode & 0xEC) == 0xA8) {
      return {((opcode & 0x10) != 0 ? "DLD " : "ILD ") + place(address, opcode, operand, false), 2};
    }
    return opcode == 0x8F ? ScmpDisassembly{"DLY " + hex(operand, 2), 2} : unknown;
  }
  if (opcode >= 0x40) {
    return (opcode & 7) == 0 && kExtension[operation] != nullptr ? ScmpDisassembly{kExtension[operation], 1} : unknown;
  }
  if (opcode < kControl.size()) {
    return {kControl[opcode], 1};
  }
  switch (opcode & 0xFC) {
  case 0x18:
    return opcode == 0x19 ? ScmpDisassembly{"SIO", 1} : unknown;
  case 0x1C:
    return {kShifts[opcode & 3], 1};
  case 0x30:
    return {"XPAL " + pointer(opcode), 1};
  case 0x34:
    return {"XPAH " + pointer(opcode), 1};
  case 0x3C:
    return {"XPPC " + pointer(opcode), 1};
  default:
    return unknown;
  }
}

} // namespace vitrine::devices
