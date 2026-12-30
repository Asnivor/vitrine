// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/cp1610/cp1610_disassembler.h"

#include <array>
#include <cstddef>
#include <string>

namespace vitrine::devices {
namespace {

constexpr unsigned kOpcode = 0x3FF;
constexpr unsigned kSdbd = 1;
constexpr std::size_t kSp = 6;
constexpr std::size_t kPc = 7;

constexpr std::array<const char*, 8> kControls = {"HLT", "SDBD", "EIS", "DIS", "J", "TCI", "CLRC", "SETC"};
constexpr std::array<const char*, 8> kOnRegister = {"", "INCR", "DECR", "COMR", "NEGR", "ADCR", "GSWD", "RSWD"};
constexpr std::array<const char*, 8> kShifts = {"SWAP", "SLL", "RLC", "SLLC", "SLR", "SAR", "RRC", "SARC"};
constexpr std::array<const char*, 8> kOperations = {"", "MVO", "MVI", "ADD", "SUB", "CMP", "AND", "XOR"};
constexpr std::array<const char*, 16> kBranches = {"B",    "BC",  "BOV",  "BPL", "BEQ",  "BLT", "BLE", "BUSC",
                                                   "NOPP", "BNC", "BNOV", "BMI", "BNEQ", "BGE", "BGT", "BESC"};

std::string hex(unsigned value) {
  static constexpr char kDigits[] = "0123456789ABCDEF";
  std::string out = "0000h";
  for (std::size_t index = 4; index-- > 0;) {
    out[index] = kDigits[value & 0xF];
    value >>= 4;
  }
  return out;
}

std::string name(std::size_t reg) { return std::string("R") + static_cast<char>('0' + reg); }

std::string jump(unsigned high, unsigned low) {
  static constexpr std::array<const char*, 4> kInterrupts = {"", "E", "D", "?"};
  const std::size_t reg = ((high >> 8) & 3) + 4;
  const std::string suffix = kInterrupts[high & 3];
  const std::string target = hex(((high & 0xFC) << 8) | (low & kOpcode));
  return reg == kPc ? "J" + suffix + " " + target : "JSR" + suffix + " " + name(reg) + "," + target;
}

std::string between_registers(std::size_t operation, std::size_t from, std::size_t to) {
  constexpr std::size_t kMove = 2;
  constexpr std::size_t kExclusiveOr = 7;
  if (operation == kMove && from == to) {
    return "TSTR " + name(to);
  }
  if (operation == kMove && to == kPc) {
    return "JR " + name(from);
  }
  if (operation == kExclusiveOr && from == to) {
    return "CLRR " + name(to);
  }
  return std::string(operation == kMove ? "MOV" : kOperations[operation]) + "R " + name(from) + "," + name(to);
}

} // namespace

emu::Disassembly disassemble_cp1610(std::uint16_t address, const std::function<std::uint16_t(std::uint16_t)>& read) {
  const unsigned opcode = read(address) & kOpcode;
  const std::size_t first = (opcode >> 3) & 7;
  const std::size_t second = opcode & 7;
  const auto operand = [&](unsigned offset) -> unsigned { return read(static_cast<std::uint16_t>(address + offset)); };

  if (opcode < 0x008) {
    return opcode == 4 ? emu::Disassembly{jump(operand(1), operand(2)), 3} : emu::Disassembly{kControls[opcode], 1};
  }
  if (opcode < 0x040) {
    if (opcode >= 0x034 && opcode < 0x038) {
      return {opcode < 0x036 ? "NOP" : "SIN", 1};
    }
    return {std::string(kOnRegister[first]) + " " + name(second), 1};
  }
  if (opcode < 0x080) {
    return {std::string(kShifts[first]) + " " + name(second & 3) + ((opcode & 4) != 0 ? ",2" : ""), 1};
  }
  if (opcode < 0x200) {
    return {between_registers(opcode >> 6, first, second), 1};
  }
  if (opcode < 0x240) {
    const unsigned offset = (opcode & 0x20) != 0 ? operand(1) ^ 0xFFFF : operand(1);
    const std::string target = hex(address + 2 + offset);
    const std::size_t condition = opcode & 0x0F;
    if ((opcode & 0x10) != 0) {
      return {"BEXT " + target + "," + std::to_string(condition), 2};
    }
    const std::string branch = kBranches[condition];
    return {branch == "NOPP" ? branch : branch + " " + target, 2};
  }

  const std::size_t operation = (opcode >> 6) & 7;
  const bool store = operation == 1;
  const std::string mnemonic = kOperations[operation];
  const auto with_register = [&](const std::string& other) {
    return store ? name(second) + "," + other : other + "," + name(second);
  };
  if (first == 0) {
    return {mnemonic + " " + with_register(hex(operand(1))), 2};
  }
  if (first == kPc) {
    const bool two_bytes = !store && (operand(0xFFFF) & kOpcode) == kSdbd;
    const unsigned value = two_bytes ? (operand(1) & 0xFF) | ((operand(2) & 0xFF) << 8) : operand(1);
    return {mnemonic + "I " + with_register("#" + hex(value)), two_bytes ? 3 : 2};
  }
  if (first == kSp && operation <= 2) {
    return {std::string(store ? "PSHR " : "PULR ") + name(second), 1};
  }
  return {mnemonic + "@ " + with_register(name(first)), 1};
}

} // namespace vitrine::devices
