// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/hmcs40/hmcs40_disassembler.h"

#include <string_view>

namespace vitrine::devices {
namespace {

// What stands after a mnemonic.
enum class Operand {
  None,
  Pointers, // X, Y or XY in its last two bits
  Reversed, // a nibble with its bits the other way round
  Nibble,
  Bit,   // two bits
  Port,  // three bits
  Page,  // five bits
  Place, // six bits: in the page, or in page 0
};

// The instructions whose word is `opcode` after `mask`. The first that fits is meant.
struct Row {
  std::uint16_t mask;
  std::uint16_t opcode;
  std::string_view name;
  Operand operand;
};
constexpr Operand kNone = Operand::None;
constexpr Row kRows[] = {
    {0x3FF, 0x000, "NOP", kNone},
    {0x3FC, 0x000, "XSP", Operand::Pointers},
    {0x3FC, 0x004, "SEM", Operand::Bit},
    {0x3FC, 0x008, "LAM", Operand::Pointers},
    {0x3F0, 0x010, "LMIIY", Operand::Reversed},
    {0x3FC, 0x020, "LBM", Operand::Pointers},
    {0x3FF, 0x024, "BLEM", kNone},
    {0x3FF, 0x030, "AMC", kNone},
    {0x3FF, 0x034, "AM", kNone},
    {0x3FF, 0x03C, "LTA", kNone},
    {0x3FF, 0x040, "LXA", kNone},
    {0x3FF, 0x045, "DAS", kNone},
    {0x3FF, 0x046, "DAA", kNone},
    {0x3FF, 0x04C, "REC", kNone},
    {0x3FF, 0x04F, "SEC", kNone},
    {0x3FF, 0x050, "LYA", kNone},
    {0x3FF, 0x054, "IY", kNone},
    {0x3FF, 0x058, "AYY", kNone},
    {0x3FF, 0x060, "LBA", kNone},
    {0x3FF, 0x064, "IB", kNone},
    {0x3F0, 0x070, "LAI", Operand::Reversed},
    {0x3F0, 0x080, "AI", Operand::Reversed},
    {0x3FF, 0x090, "SED", kNone},
    {0x3FF, 0x094, "TD", kNone},
    {0x3FF, 0x0A0, "SEIF1", kNone},
    {0x3FF, 0x0A1, "SECF", kNone},
    {0x3FF, 0x0A2, "SEIF0", kNone},
    {0x3FF, 0x0A4, "SEIE", kNone},
    {0x3FF, 0x0A5, "SETF", kNone},
    {0x3F8, 0x0C0, "LAR", Operand::Port},
    {0x3FC, 0x0D0, "SEDD", Operand::Bit},
    {0x3F8, 0x0E0, "LBR", Operand::Port},
    {0x3F0, 0x0F0, "XAMR", Operand::Nibble},
    {0x3FE, 0x110, "LMAIY", Operand::Pointers},
    {0x3FE, 0x114, "LMADY", Operand::Pointers},
    {0x3FF, 0x118, "LAY", kNone},
    {0x3FF, 0x120, "OR", kNone},
    {0x3FF, 0x124, "ANEM", kNone},
    {0x3F0, 0x140, "LXI", Operand::Reversed},
    {0x3F0, 0x150, "LYI", Operand::Reversed},
    {0x3F0, 0x160, "LBI", Operand::Reversed},
    {0x3F0, 0x170, "LTI", Operand::Reversed},
    {0x3FF, 0x1A0, "TIF1", kNone},
    {0x3FF, 0x1A1, "TI1", kNone},
    {0x3FF, 0x1A2, "TIF0", kNone},
    {0x3FF, 0x1A3, "TI0", kNone},
    {0x3FF, 0x1A5, "TTF", kNone},
    {0x3C0, 0x1C0, "BR", Operand::Place},
    {0x3FC, 0x200, "TM", Operand::Bit},
    {0x3FC, 0x204, "REM", Operand::Bit},
    {0x3FC, 0x208, "XMA", Operand::Pointers},
    {0x3F0, 0x210, "MNEI", Operand::Reversed},
    {0x3FC, 0x220, "XMB", Operand::Pointers},
    {0x3FF, 0x224, "ROTR", kNone},
    {0x3FF, 0x225, "ROTL", kNone},
    {0x3FF, 0x230, "SMC", kNone},
    {0x3FF, 0x234, "ALEM", kNone},
    {0x3FF, 0x23C, "LAT", kNone},
    {0x3FF, 0x240, "LASPX", kNone},
    {0x3FF, 0x244, "NEGA", kNone},
    {0x3FF, 0x24F, "TC", kNone},
    {0x3FF, 0x250, "LASPY", kNone},
    {0x3FF, 0x254, "DY", kNone},
    {0x3FF, 0x258, "SYY", kNone},
    {0x3FF, 0x260, "LAB", kNone},
    {0x3FF, 0x267, "DB", kNone},
    {0x3F0, 0x270, "ALEI", Operand::Reversed},
    {0x3F0, 0x280, "YNEI", Operand::Reversed},
    {0x3FF, 0x290, "RED", kNone},
    {0x3FF, 0x2A0, "REIF1", kNone},
    {0x3FF, 0x2A1, "RECF", kNone},
    {0x3FF, 0x2A2, "REIF0", kNone},
    {0x3FF, 0x2A4, "REIE", kNone},
    {0x3FF, 0x2A5, "RETF", kNone},
    {0x3F8, 0x2C0, "LRA", Operand::Port},
    {0x3FC, 0x2D0, "REDD", Operand::Bit},
    {0x3F8, 0x2E0, "LRB", Operand::Port},
    {0x3FF, 0x320, "COMB", kNone},
    {0x3FF, 0x324, "BNEM", kNone},
    {0x3E0, 0x340, "LPU", Operand::Page},
    {0x3F8, 0x360, "TBR", Operand::Port},
    {0x3F8, 0x368, "P", Operand::Port},
    {0x3FF, 0x3A4, "RTNI", kNone},
    {0x3FF, 0x3A7, "RTN", kNone},
    {0x3C0, 0x3C0, "CAL", Operand::Place},
};

[[nodiscard]] std::string hex(unsigned value, int digits) {
  std::string text = "$";
  for (int digit = digits - 1; digit >= 0; --digit) {
    text += "0123456789ABCDEF"[value >> (4 * digit) & 0xF];
  }
  return text;
}

} // namespace

std::string disassemble_hmcs40(std::uint16_t opcode, std::uint16_t (*translate)(std::uint16_t place)) {
  for (const Row& row : kRows) {
    if ((opcode & row.mask) != row.opcode) {
      continue;
    }
    const std::string name(row.name);
    const unsigned low = opcode & 0xFu;
    switch (row.operand) {
    case Operand::Pointers:
      return name + ((low & 1) != 0 ? "X" : "") + ((low & 2) != 0 ? "Y" : "");
    case Operand::Reversed:
      return name + " " + hex((low & 1) << 3 | (low & 2) << 1 | (low & 4) >> 1 | low >> 3, 1);
    case Operand::Nibble:
      return name + " " + hex(low, 1);
    case Operand::Bit:
      return name + " " + std::to_string(low & 3);
    case Operand::Port:
      return name + " " + std::to_string(low & 7);
    case Operand::Page:
      return name + " " + hex(opcode & 0x1Fu, 2);
    case Operand::Place: {
      const auto place = static_cast<std::uint16_t>(opcode & 0x3F);
      return name + " " + hex(translate != nullptr ? translate(place) : place, 2);
    }
    case Operand::None:
      return name;
    }
  }
  return "?";
}

} // namespace vitrine::devices
