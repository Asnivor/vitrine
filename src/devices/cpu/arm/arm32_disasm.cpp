// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/arm/arm.h"
#include "devices/cpu/arm/arm32.h"

#include <bit>
#include <format>

namespace vitrine::devices {

std::string arm32_disassemble(std::uint32_t address, std::uint32_t instruction) {
  constexpr std::array<const char*, 16> kConditions = {"EQ", "NE", "CS", "CC", "MI", "PL", "VS", "VC",
                                                       "HI", "LS", "GE", "LT", "GT", "LE", "",   "NV"};
  const char* const condition = kConditions[instruction >> 28];
  const char* const psr = (instruction & (1u << 22)) != 0 ? "SPSR" : "CPSR";
  const auto reg = [](std::uint32_t index) { return index == 15 ? std::string("PC") : std::format("R{}", index); };
  if ((instruction & 0x0FBF0FFF) == 0x010F0000) {
    return std::format("MRS{} {}, {}", condition, reg(instruction >> 12 & 15), psr);
  }
  const bool immediate = (instruction & (1u << 25)) != 0;
  if ((instruction & 0x0DB0F000) == 0x0120F000 && (immediate || (instruction & 0xFF0) == 0)) {
    const bool flags = (instruction & (1u << 19)) != 0;
    const bool control = (instruction & (1u << 16)) != 0;
    const char* const fields = flags && control ? "" : flags ? "_flg" : control ? "_ctl" : "_none";
    const std::string source =
        immediate ? std::format("#&{:X}", std::rotr(instruction & 0xFF, static_cast<int>(instruction >> 7 & 30)))
                  : reg(instruction & 15);
    return std::format("MSR{} {}{}, {}", condition, psr, fields, source);
  }
  if ((instruction & 0x0E000000) == 0x0A000000) {
    const auto offset = static_cast<std::uint32_t>(static_cast<std::int32_t>(instruction << 8) >> 6);
    return std::format("{}{} &{:08X}", (instruction & (1u << 24)) != 0 ? "BL" : "B", condition, address + 8 + offset);
  }
  return arm_disassemble(address, instruction);
}

} // namespace vitrine::devices
