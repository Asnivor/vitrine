// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/amis2000/amis2000_disassembler.h"

#include <array>
#include <cstddef>
#include <format>

namespace vitrine::devices {

std::string disassemble_amis2000(std::uint16_t address, std::uint8_t opcode) {
  constexpr std::array<const char*, 0x30> kNames = {
      "NOP",  "HALT", "RT",  "RTS",  "PSH", "PSL",  "AND", "SOS", "SBE",  "SZC", "STC", "RSC",
      "LAE",  "XAE",  "INP", "EUR",  "CMA", "XABU", "LAB", "XAB", "ADCS", "XOR", "ADD", "SAM",
      "DISB", "MVS",  "OUT", "DISN", "SZM", "SZM",  "SZM", "SZM", "STM",  "STM", "STM", "STM",
      "RSM",  "RSM",  "RSM", "RSM",  "LDF", "SZI",  "RF1", "SF1", "RF2",  "SF2", "TF1", "TF2"};
  constexpr std::array<const char*, 8> kWithFile = {"XCI", "XCD", "XC", "LAM", "LBZ", "LBF", "LBE", "LBEP"};

  const unsigned number = opcode & 0x0Fu;
  const unsigned place = opcode & 0x3Fu;
  if (opcode < kNames.size()) {
    const bool with_bit = opcode >= 0x1C && opcode < 0x28;
    const char* const name = kNames[opcode];
    return with_bit ? std::format("{} {}", name, opcode & 3) : name;
  }
  if (opcode < 0x50) {
    const std::size_t which = (opcode - std::size_t{0x30}) >> 2;
    return std::format("{} {}", kWithFile[which], opcode < 0x40 ? ~unsigned{opcode} & 3 : opcode & 3u);
  }
  if (opcode < 0x60) {
    return std::format("ADIS {}", number);
  }
  if (opcode < 0x70) {
    return std::format("PP {}", ~number & 0x0F);
  }
  if (opcode < 0x80) {
    return std::format("LAI {}", number);
  }
  if (opcode < 0xC0) {
    return std::format("JMS {:03X}", 0x3C0 | place);
  }
  return std::format("JMP {:03X}", (address & 0x7C0u) | place);
}

} // namespace vitrine::devices
