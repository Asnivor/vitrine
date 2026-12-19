// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/arm/arm.h"

#include <format>

namespace vitrine::devices {
namespace {
std::string register_name(unsigned index) { return index == ArmRegisters::kPc ? "PC" : std::format("R{}", index); }

std::string shifted_register(std::uint32_t instruction) {
  constexpr const char* kShifts[] = {"LSL", "LSR", "ASR", "ROR"};
  const auto source = register_name(instruction & 15);
  const unsigned type = (instruction >> 5) & 3;
  const unsigned amount = (instruction >> 7) & 31;
  if ((instruction & 16) != 0) {
    return std::format("{}, {} {}", source, kShifts[type], register_name((instruction >> 8) & 15));
  }
  if (amount == 0 && (type == 0 || type == 3)) {
    return source + (type == 3 ? ", RRX" : "");
  }
  return std::format("{}, {} #{}", source, kShifts[type], amount == 0 ? 32 : amount);
}
} // namespace

std::string arm_disassemble(std::uint32_t address, std::uint32_t instruction) {
  constexpr const char* kConditions[] = {"EQ", "NE", "CS", "CC", "MI", "PL", "VS", "VC",
                                         "HI", "LS", "GE", "LT", "GT", "LE", "",   "NV"};
  constexpr const char* kOperations[] = {"AND", "EOR", "SUB", "RSB", "ADD", "ADC", "SBC", "RSC",
                                         "TST", "TEQ", "CMP", "CMN", "ORR", "MOV", "BIC", "MVN"};
  const std::string condition = kConditions[instruction >> 28];
  const unsigned group = (instruction >> 25) & 7;
  const auto base = register_name((instruction >> 16) & 15);
  const auto destination = register_name((instruction >> 12) & 15);
  const auto source = register_name(instruction & 15);
  const auto coprocessor = (instruction >> 8) & 15;
  const bool pre = (instruction & (1 << 24)) != 0;
  const bool up = (instruction & (1 << 23)) != 0;
  const bool byte = (instruction & (1 << 22)) != 0;
  const bool write_back = (instruction & (1 << 21)) != 0;
  const bool load = (instruction & (1 << 20)) != 0;
  if (group == 0 && (instruction & 0x90) == 0x90) {
    if ((instruction & 0x0fc000f0) == 0x90) {
      return std::format("{}{}{} {}, {}, {}{}", write_back ? "MLA" : "MUL", condition, load ? "S" : "", base, source,
                         register_name(coprocessor), write_back ? ", " + destination : "");
    }
    if ((instruction & 0x0fb00ff0) == 0x01000090) {
      return std::format("SWP{}{} {}, {}, [{}]", condition, byte ? "B" : "", destination, source, base);
    }
    return "Undefined";
  }
  if (group <= 1) {
    const unsigned operation = (instruction >> 21) & 15;
    const bool test = operation >= 8 && operation <= 11;
    std::string text = kOperations[operation] + condition;
    if (test && destination == "PC") {
      text += "P";
    } else if (!test && load) {
      text += "S";
    }
    text += " ";
    if (!test) {
      text += destination + ", ";
    }
    if (operation != 13 && operation != 15) {
      text += base + ", ";
    }
    return text + (group == 0 ? shifted_register(instruction)
                              : std::format("#&{:X}",
                                            std::rotr(instruction & 255, static_cast<int>((instruction >> 7) & 30))));
  }
  if (group == 2 || group == 3 || group == 6) {
    if (group == 3 && (instruction & 16) != 0) {
      return "Undefined";
    }
    auto text = group == 6 ? std::format("{}{}{} P{}, C{}", load ? "LDC" : "STC", condition, byte ? "L" : "",
                                         coprocessor, (instruction >> 12) & 15)
                           : std::format("{}{}{}{} {}", load ? "LDR" : "STR", condition, byte ? "B" : "",
                                         !pre && write_back ? "T" : "", destination);
    text += ", [" + base;
    if (!pre) {
      text += "]";
    }
    const auto offset = group == 6 ? (instruction & 255) * 4 : instruction & 4095;
    if (group == 3 || offset != 0 || !pre) {
      const std::string sign = up ? "" : "-";
      text += ", " + (group == 3 ? sign + shifted_register(instruction) : std::format("#{}{}", sign, offset));
    }
    return text + (pre ? (write_back ? "]!" : "]") : "");
  }
  if (group == 4) {
    std::string list;
    for (unsigned i = 0; i < 16; ++i) {
      if ((instruction & (1u << i)) != 0) {
        if (!list.empty()) {
          list += ", ";
        }
        list += register_name(i);
      }
    }
    return std::format("{}{}{}{} {}{}, {{{}}}{}", load ? "LDM" : "STM", condition, up ? "I" : "D", pre ? "B" : "A",
                       base, write_back ? "!" : "", list, byte ? "^" : "");
  }
  if (group == 5) {
    return std::format("{}{} &{:07X}", pre ? "BL" : "B", condition,
                       (address + 8 + (instruction << 2)) & ArmRegisters::kProgram);
  }
  if (pre) {
    return std::format("SWI{} &{:X}", condition, instruction & 0xffffff);
  }
  const bool transfer = (instruction & 16) != 0;
  return std::format("{}{} P{}, {}, {}, C{}, C{}, {}", transfer ? (load ? "MRC" : "MCR") : "CDP", condition,
                     coprocessor, transfer ? (instruction >> 21) & 7 : (instruction >> 20) & 15,
                     transfer ? destination : std::format("C{}", (instruction >> 12) & 15), (instruction >> 16) & 15,
                     instruction & 15, (instruction >> 5) & 7);
}
} // namespace vitrine::devices
