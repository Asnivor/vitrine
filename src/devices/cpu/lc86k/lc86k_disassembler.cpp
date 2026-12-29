// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/lc86k/lc86k_disassembler.h"

#include <string_view>

namespace vitrine::devices {
namespace {

std::string hex(unsigned value, int digits) {
  constexpr std::string_view kDigits = "0123456789ABCDEF";
  std::string text = "$";
  for (int shift = (digits - 1) * 4; shift >= 0; shift -= 4) {
    text += kDigits[value >> shift & 15];
  }
  return text;
}
std::string constant(unsigned value) { return "#" + hex(value, 2); }

} // namespace

Lc86kDisassembly lc86k_disassemble(std::uint16_t address, const std::array<std::uint8_t, kLc86kLongest>& code) {
  constexpr std::array<const char*, 16> kNames = {"ld",  "st",   "mov", "be",   "bne", "dbnz", "inc", "dec",
                                                  "add", "addc", "sub", "subc", "xch", "or",   "and", "xor"};
  const unsigned op = code[0], first = code[1], second = code[2], row = op >> 4;
  const std::string name = kNames[row];
  // To a place `offset` bytes from an instruction's end.
  const auto near = [address](unsigned offset, unsigned length) {
    return hex((address + length + (offset ^ 0x80U) - 0x80U) & 0xFFFF, 4);
  };
  if ((op & 8) != 0) {
    const std::string at_bit = hex((op & 0x10) << 4 | first, 3) + ", " + std::to_string(op & 7);
    const unsigned page = (address + 2U) & 0xF000;
    const std::string target = hex(page | (op & 0x10) << 7 | (op & 7) << 8 | first, 4);
    constexpr std::array<const char*, 8> kKinds = {"call", "jmp", "bpc", "bp", "bn", "not1", "clr1", "set1"};
    const unsigned kind = row >> 1;
    const std::string start = std::string(kKinds[kind]) + " ";
    if (kind < 2) {
      return {start + target, 2};
    }
    return kind < 5 ? Lc86kDisassembly{start + at_bit + ", " + near(second, 3), 3}
                    : Lc86kDisassembly{start + at_bit, 2};
  }
  const bool by_pointer = (op & 4) != 0;
  if (by_pointer || (op & 2) != 0) {
    const std::string place = by_pointer ? "@r" + std::to_string(op & 3) : hex((op & 1) << 8 | first, 3);
    const int length = by_pointer ? 1 : 2;
    switch (row) {
    case 2:
      return {name + " " + constant(by_pointer ? first : second) + ", " + place, length + 1};
    case 3:
    case 4:
      return by_pointer ? Lc86kDisassembly{name + " " + place + ", " + constant(first) + ", " + near(second, 3), 3}
                        : Lc86kDisassembly{name + " " + place + ", " + near(second, 3), 3};
    case 5:
      return {name + " " + place + ", " + near(by_pointer ? first : second, static_cast<unsigned>(length) + 1),
              length + 1};
    default:
      return {name + " " + place, length};
    }
  }
  const std::string word = hex(first << 8 | second, 4);
  const std::string far = hex((address + 2U + (second << 8 | first)) & 0xFFFF, 4);
  switch (op) {
  case 0x00:
    return {"nop", 1};
  case 0x01:
    return {"br " + near(first, 2), 2};
  case 0x10:
    return {"callr " + far, 3};
  case 0x11:
    return {"brf " + far, 3};
  case 0x20:
    return {"callf " + word, 3};
  case 0x21:
    return {"jmpf " + word, 3};
  case 0x30:
    return {"mul", 1};
  case 0x31:
  case 0x41:
    return {name + " " + constant(first) + ", " + near(second, 3), 3};
  case 0x40:
    return {"div", 1};
  case 0x50:
    return {"ldf", 1};
  case 0x51:
    return {"stf", 1};
  case 0x60:
  case 0x61:
    return {"push " + hex((op & 1) << 8 | first, 3), 2};
  case 0x70:
  case 0x71:
    return {"pop " + hex((op & 1) << 8 | first, 3), 2};
  case 0x80:
    return {"bz " + near(first, 2), 2};
  case 0x90:
    return {"bnz " + near(first, 2), 2};
  case 0xA0:
    return {"ret", 1};
  case 0xB0:
    return {"reti", 1};
  case 0xC0:
    return {"ror", 1};
  case 0xC1:
    return {"ldc", 1};
  case 0xD0:
    return {"rorc", 1};
  case 0xE0:
    return {"rol", 1};
  case 0xF0:
    return {"rolc", 1};
  default:
    return {name + " " + constant(first), 2};
  }
}

} // namespace vitrine::devices
