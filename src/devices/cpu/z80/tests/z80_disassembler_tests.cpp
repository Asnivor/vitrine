// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/z80/z80_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>
#include <vector>

using vitrine::devices::disassemble_z80;
using vitrine::devices::Z80Disassembly;

namespace {

Z80Disassembly dis(std::initializer_list<std::uint8_t> bytes, std::uint16_t at = 0x8000) {
  std::vector<std::uint8_t> mem(0x10000, 0);
  std::uint16_t a = at;
  for (const auto b : bytes) {
    mem[a++] = b;
  }
  return disassemble_z80(at, [&mem](std::uint16_t addr) { return mem[addr]; });
}

void check(std::initializer_list<std::uint8_t> bytes, const char* text) {
  const auto d = dis(bytes);
  INFO(text);
  CHECK(d.text == text);
  CHECK(d.length == static_cast<int>(bytes.size()));
}

} // namespace

TEST_CASE("Z80 disassembly: unprefixed", "[z80][disassembler]") {
  check({0x00}, "NOP");
  check({0x3E, 0x3F}, "LD A, 3Fh");
  check({0x21, 0x34, 0x12}, "LD HL, 1234h");
  check({0x32, 0x00, 0x40}, "LD (4000h), A");
  check({0x20, 0xFB}, "JR NZ, -05h");
  check({0x10, 0x10}, "DJNZ +10h");
  check({0x69}, "LD L, C");  // BizHawk's table says "LD L, B"
  check({0xD3, 0xFE}, "OUT FEh, A");  // BizHawk's notation throughout: no brackets on ports
  check({0xCD, 0x00, 0x3D}, "CALL 3D00h");
}

TEST_CASE("Z80 disassembly: CB and ED", "[z80][disassembler]") {
  check({0xCB, 0x00}, "RLC B");
  check({0xCB, 0x7E}, "BIT 7, (HL)");
  check({0xED, 0xB0}, "LDIR");
  check({0xED, 0x56}, "IM $1");  // $ on IM and RST
  check({0xED, 0x43, 0x10, 0x5C}, "LD (5C10h), BC");
}

TEST_CASE("Z80 disassembly: index registers", "[z80][disassembler]") {
  check({0xDD, 0x21, 0x00, 0x5C}, "LD IX, 5C00h");
  check({0xFD, 0x35, 0x05}, "DEC (IY+05h)");
  check({0xDD, 0x7E, 0xFE}, "LD A, (IX-02h)");
  // the displacement, then the immediate (BizHawk read them the other way round)
  check({0xDD, 0x36, 0x02, 0xAA}, "LD (IX+02h), AAh");
  // DD CB d op: the opcode comes after the displacement
  check({0xDD, 0xCB, 0x03, 0x46}, "BIT 0, (IX+03h)");
  check({0xFD, 0xCB, 0xFF, 0xC6}, "SET 0 (IY-01h)");  // no comma after SET/RES on (IX+d)
}

TEST_CASE("Z80 disassembly wraps at the top of memory", "[z80][disassembler]") {
  const auto d = dis({0x21, 0x34, 0x12}, 0xFFFF);  // LD HL, nn spanning &FFFF, &0000, &0001
  CHECK(d.length == 3);
}
