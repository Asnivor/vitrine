// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/pic165x/pic165x_disassembler.h"

#include <array>
#include <cstddef>
#include <format>

namespace vitrine::devices {

std::string disassemble_pic165x(std::uint16_t opcode) {
  constexpr std::array<const char*, 16> kOnByte = {"MOVWF", "CLRF",  "SUBWF", "DECF",  "IORWF", "ANDWF",
                                                   "XORWF", "ADDWF", "MOVF",  "COMF",  "INCF",  "DECFSZ",
                                                   "RRF",   "RLF",   "SWAPF", "INCFSZ"};
  constexpr std::array<const char*, 4> kOnBit = {"BCF", "BSF", "BTFSC", "BTFSS"};
  constexpr std::array<const char*, 4> kLiteral = {"MOVLW", "IORLW", "ANDLW", "XORLW"};

  const int file = opcode & 0x1F;
  const int literal = opcode & 0xFF;
  const bool to_file = (opcode & 0x20) != 0;
  const auto group = static_cast<std::size_t>((opcode >> 8) & 0x0F);
  if (group < 4) {
    const auto operation = static_cast<std::size_t>((opcode >> 6) & 0x0F);
    if (operation == 0) {
      return to_file ? std::format("MOVWF {:02X}", file) : "NOP";
    }
    if (operation == 1) {
      return to_file ? std::format("CLRF {:02X}", file) : "CLRW";
    }
    return std::format("{} {:02X},{}", kOnByte[operation], file, to_file ? 'F' : 'W');
  }
  if (group < 8) {
    return std::format("{} {:02X},{}", kOnBit[group - 4], file, (opcode >> 5) & 7);
  }
  if (group == 8) {
    return std::format("RETLW {:02X}", literal);
  }
  if (group == 9) {
    return std::format("CALL {:03X}", literal);
  }
  if (group < 12) {
    return std::format("GOTO {:03X}", opcode & 0x1FF);
  }
  return std::format("{} {:02X}", kLiteral[group - 12], literal);
}

} // namespace vitrine::devices
