// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Juergen Buchmueller
// Derived from: MAME @ db241df3f0 src/devices/cpu/f8/f8dasm.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.
//   The mnemonics in tables.

#include "devices/cpu/f8/f8_disassembler.h"

#include <array>
#include <cstddef>
#include <string_view>

namespace vitrine::devices {
namespace {

// 00h to 1Fh.
constexpr std::array<std::string_view, 32> kSimple = {
    "LR   A,KU", "LR   A,KL", "LR   A,QU", "LR   A,QL", "LR   KU,A", "LR   KL,A", "LR   QU,A", "LR   QL,A",
    "LR   K,P",  "LR   P,K",  "LR   A,IS", "LR   IS,A", "PK",        "LR   P0,Q", "LR   Q,DC", "LR   DC,Q",
    "LR   DC,H", "LR   H,DC", "SR   1",    "SL   1",    "SR   4",    "SL   4",    "LM",        "ST",
    "COM",       "LNK",       "DI",        "EI",        "POP",       "LR   W,J",  "LR   J,W",  "INC"};
constexpr std::array<std::string_view, 8> kImmediate = {"LI", "NI", "OI", "XI", "AI", "CI", "IN", "OUT"};
constexpr std::array<std::string_view, 8> kMemory = {"AM", "AMD", "NM", "OM", "XM", "CM", "ADC", "BR7"};
constexpr std::array<std::string_view, 15> kRegisters = {"0", "1", "2",  "3",  "4", "5", "6", "7",
                                                         "8", "J", "HU", "HL", "S", "I", "D"};

std::string hex(int value, int digits) {
  constexpr std::string_view kDigits = "0123456789ABCDEF";
  std::string out(static_cast<std::size_t>(digits), '0');
  for (int index = digits - 1; index >= 0; --index) {
    out[static_cast<std::size_t>(index)] = kDigits[static_cast<std::size_t>(value & 0xF)];
    value >>= 4;
  }
  return "H'" + out + "'";
}
std::string padded(std::string_view mnemonic) {
  constexpr std::size_t kWidth = 5;
  std::string out(mnemonic);
  out.resize(kWidth, ' ');
  return out;
}

} // namespace

F8Disassembly disassemble_f8(std::uint16_t address, const std::function<std::uint8_t(std::uint16_t)>& peek) {
  const auto byte = [&](int offset) { return peek(static_cast<std::uint16_t>(address + offset)); };
  const auto word = [&] { return hex((byte(1) << 8) | byte(2), 4); };
  const auto target = [&] { return hex((address + 1 + static_cast<std::int8_t>(byte(1))) & 0xFFFF, 4); };
  const std::uint8_t opcode = byte(0);
  const int field = opcode & 0x0F;
  const auto with_register = [&](std::string_view mnemonic) -> F8Disassembly {
    return field == 15 ? F8Disassembly{"ILLEGAL", 1}
                       : F8Disassembly{padded(mnemonic) + std::string(kRegisters[static_cast<std::size_t>(field)]), 1};
  };

  switch (opcode >> 4) {
  case 0x0:
  case 0x1:
    return {std::string(kSimple[opcode]), 1};
  case 0x2:
    if (field < 8) {
      return {padded(kImmediate[static_cast<std::size_t>(field)]) + hex(byte(1), 2), 2};
    }
    switch (field) {
    case 0x8:
      return {padded("PI") + word(), 3};
    case 0x9:
      return {padded("JMP") + word(), 3};
    case 0xA:
      return {padded("DCI") + word(), 3};
    case 0xB:
      return {"NOP", 1};
    case 0xC:
      return {"XDC", 1};
    default:
      return {"ILLEGAL", 1};
    }
  case 0x3:
    return with_register("DS");
  case 0x4:
    return field == 15 ? F8Disassembly{"ILLEGAL", 1}
                       : F8Disassembly{"LR   A," + std::string(kRegisters[static_cast<std::size_t>(field)]), 1};
  case 0x5: {
    auto out = with_register("LR");
    if (field != 15) {
      out.text += ",A";
    }
    return out;
  }
  case 0x6:
    return {padded(field < 8 ? "LISU" : "LISL") + std::to_string(field & 7), 1};
  case 0x7:
    return {field == 0 ? std::string("CLR") : padded("LIS") + hex(field, 2), 1};
  case 0x8:
    if (field >= 8) {
      const auto mnemonic = kMemory[static_cast<std::size_t>(field - 8)];
      return field == 15 ? F8Disassembly{padded(mnemonic) + target(), 2} : F8Disassembly{std::string(mnemonic), 1};
    }
    switch (field) {
    case 1:
    case 5:
      return {padded("BP") + target(), 2};
    case 2:
      return {padded("BC") + target(), 2};
    case 4:
      return {padded("BZ") + target(), 2};
    default:
      return {padded("BT") + hex(field, 2) + "," + target(), 2};
    }
  case 0x9:
    switch (field) {
    case 0:
      return {padded("BR") + target(), 2};
    case 1:
    case 5:
      return {padded("BM") + target(), 2};
    case 2:
      return {padded("BNC") + target(), 2};
    case 4:
      return {padded("BNZ") + target(), 2};
    case 8:
      return {padded("BNO") + target(), 2};
    default:
      return {padded("BF") + hex(field, 2) + "," + target(), 2};
    }
  case 0xA:
  case 0xB:
    if (field == 2 || field == 3) {
      return {"ILLEGAL", 1};
    }
    return {padded((opcode & 0x10) != 0 ? "OUTS" : "INS") + (field < 2 ? std::to_string(field) : hex(field, 2)), 1};
  case 0xC:
    return with_register("AS");
  case 0xD:
    return with_register("ASD");
  case 0xE:
    return with_register("XS");
  default:
    return with_register("NS");
  }
}

} // namespace vitrine::devices
