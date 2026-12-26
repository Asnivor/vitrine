// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/capricorn/capricorn_disassembler.h"

#include <array>

namespace vitrine::devices {

namespace {

std::string hex(unsigned value, int digits) {
  static constexpr char kDigits[] = "0123456789ABCDEF";
  std::string out(static_cast<std::size_t>(digits), '0');
  for (int index = digits - 1; index >= 0; --index) {
    out[static_cast<std::size_t>(index)] = kDigits[value & 0xF];
    value >>= 4;
  }
  return out;
}

std::string register_name(unsigned number) {
  std::string name = "R";
  name += static_cast<char>('0' + (number >> 3 & 7));
  name += static_cast<char>('0' + (number & 7));
  return name;
}

// The instructions from 80 to 97, a pair each (one byte, or many).
constexpr std::array<const char*, 12> kUnary{"EL", "ER", "LL", "LR", "IC", "DC", "TC", "NC", "TS", "CL", "OR", "XR"};
// The conditions of F0 to FF.
constexpr std::array<const char*, 16> kJumps{"JMP", "JNO", "JOD", "JEV", "JNG", "JPS", "JNZ", "JZR",
                                             "JEN", "JEZ", "JNC", "JCY", "JLZ", "JLN", "JRZ", "JRN"};
constexpr std::array<const char*, 8> kPlain{"BIN", "BCD", "SAD", "DCE", "ICE", "CLE", "RTN", "PAD"};

} // namespace

CapricornDisassembly disassemble_capricorn(std::uint16_t address,
                                           const std::function<std::uint8_t(std::uint16_t)>& read, int drp) {
  const auto byte_at = [&](int offset) { return read(static_cast<std::uint16_t>(address + offset)); };
  const auto word_at = [&](int offset) { return static_cast<unsigned>(byte_at(offset) | byte_at(offset + 1) << 8); };
  const std::uint8_t opcode = byte_at(0);

  if (opcode < 0x80) {
    const std::string name = (opcode & 0x40) != 0 ? "DRP " : "ARP ";
    // R1 can't be pointed at: its number means "the register that R0 names"
    return {name + ((opcode & 0x3F) == 1 ? std::string("R*") : register_name(opcode & 0x3F)), 1};
  }
  if (opcode >= 0x98 && opcode <= 0x9F) {
    return {kPlain[opcode - 0x98], 1};
  }
  if (opcode >= 0xF0) {
    const auto target = static_cast<std::uint16_t>(address + 2 + static_cast<std::int8_t>(byte_at(1)));
    return {std::string(kJumps[opcode - 0xF0]) + " " + hex(target, 4) + "h", 2};
  }

  const bool multibyte = (opcode & 0x01) != 0;
  const char size = multibyte ? 'M' : 'B';
  if (opcode < 0x98) {
    const unsigned index = static_cast<unsigned>(opcode - 0x80) >> 1;
    return {std::string(kUnary[index]) + size + (index >= 10 ? " DR,AR" : " DR"), 1};
  }

  // How many bytes a literal has.
  const auto literal_bytes = [&](bool many) {
    if (!many) {
      return 1;
    }
    if (drp < 0) {
      return 2;
    }
    const int last = (drp & 0x20) != 0 ? (drp | 7) : (drp | 1);
    return last - drp + 1;
  };
  const auto literal = [&](bool many) {
    const int count = literal_bytes(many);
    std::string text = "=";
    for (int index = 0; index < count; ++index) {
      text += (index != 0 ? "," : "") + hex(byte_at(1 + index), 2);
    }
    return CapricornDisassembly{text, 1 + count};
  };
  const auto with = [](const std::string& name, const CapricornDisassembly& operand) {
    return CapricornDisassembly{name + " DR," + operand.text, operand.length};
  };
  const std::string direct_address = "=" + hex(word_at(1), 4) + "h";
  const std::string indexed_address = "XAR," + hex(word_at(1), 4) + "h";

  if (opcode >= 0xA0 && opcode <= 0xBF) { // LD and ST in their eight modes
    const std::string name = std::string((opcode & 0x02) != 0 ? "ST" : "LD") + size;
    switch (opcode >> 2 & 7) {
    case 0:
      return {name + " DR,AR", 1};
    case 1:
      return {name + "D DR,AR", 1};
    case 2:
      return with(name, literal(multibyte));
    case 3:
      return {name + "I DR,AR", 1};
    case 4:
      return {name + "D DR," + direct_address, 3};
    case 5:
      return {name + "D DR," + indexed_address, 3};
    case 6:
      return {name + "I DR," + direct_address, 3};
    default:
      return {name + "I DR," + indexed_address, 3};
    }
  }

  if (opcode >= 0xE0) { // the address register's stack
    const std::string name =
        std::string((opcode & 0x04) != 0 ? "PU" : "PO") + size + ((opcode & 0x08) != 0 ? 'I' : 'D');
    return {name + " DR," + ((opcode & 0x02) != 0 ? "-AR" : "+AR"), 1};
  }

  switch (opcode) {
  case 0xC6:
    return {"JSB " + indexed_address, 3};
  case 0xCE:
    return {"JSB " + direct_address, 3};
  case 0xC7:
    return {"ANM DR,AR", 1};
  case 0xCF:
    return with("ANM", literal(true));
  case 0xD7:
    return {"ANMD DR," + direct_address, 3};
  case 0xDF:
    return {"ANMD DR,AR", 1};
  case 0xD6:
  case 0xDE:
    return {"DATA " + hex(opcode, 2), 1};
  default:
    break;
  }

  // CM, AD and SB: C0-C5 on a register, C8-CD a literal, D0-D5 an address, D8-DD the address in a register
  constexpr std::array<const char*, 3> kArithmetic{"CM", "AD", "SB"};
  const std::string name = std::string(kArithmetic[static_cast<unsigned>(opcode & 0x06) >> 1]) + size;
  switch (opcode & 0x18) {
  case 0x00:
    return {name + " DR,AR", 1};
  case 0x08:
    return with(name, literal(multibyte));
  case 0x10:
    return {name + "D DR," + direct_address, 3};
  default:
    return {name + "D DR,AR", 1};
  }
}

} // namespace vitrine::devices
