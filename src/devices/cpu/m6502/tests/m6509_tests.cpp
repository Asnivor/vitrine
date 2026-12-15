// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The MOS 6509's bank registers and its two bank-Y indirect opcodes.

#include "devices/cpu/m6502/m6502.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <vector>

using vitrine::devices::M6502;
using vitrine::devices::M6502Variant;

namespace {

// A 1 MB address space: 16 banks of 64K. Reads log their physical address for the tests.
struct BankedLink {
  std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(16 * 0x10000, 0);
  std::vector<std::uint32_t> history;
  std::uint32_t last_read = 0, last_write = 0;
  int reads = 0, writes = 0;

  std::uint8_t read20(std::uint32_t address) {
    last_read = address;
    history.push_back(address);
    ++reads;
    return memory[address & 0xFFFFF];
  }
  void write20(std::uint32_t address, std::uint8_t value) {
    last_write = address;
    history.push_back(address);
    ++writes;
    memory[address & 0xFFFFF] = value;
  }
};

} // namespace

TEST_CASE("6509: bank registers reset to 0x0F, read back and select the memory bank", "[m6509]") {
  BankedLink link;
  M6502<BankedLink> cpu(link, M6502Variant::Nmos6509);
  CHECK(cpu.bank_i() == 0x0F);
  CHECK(cpu.bank_y() == 0x0F);
  // LDA #$05; STA $00 (changes bank_i to 5); LDA $1234 (reads bank 5, fetched from bank 5)
  const std::uint16_t base = 0x001000;
  const std::uint32_t b5 = 5u << 16;
  link.memory[0xF0000 + base + 0] = 0xA9;  // LDA #$05
  link.memory[0xF0000 + base + 1] = 0x05;
  link.memory[0xF0000 + base + 2] = 0x85;  // STA $00
  link.memory[0xF0000 + base + 3] = 0x00;
  link.memory[b5 + base + 4] = 0xAD;  // LDA $1234
  link.memory[b5 + base + 5] = 0x34;
  link.memory[b5 + base + 6] = 0x12;
  link.memory[b5 + 0x1234] = 0x42;
  link.memory[0x1234] = 0x99;
  cpu.jump(base, 0xA9);
  for (int i = 0; i < 40 && cpu.A != 0x42; ++i) {
    cpu.tick();
  }
  CHECK(cpu.bank_i() == 0x05);
  CHECK(cpu.A == 0x42);
  CHECK((link.last_read & 0xF0000) == b5);

  // Writing $01 changes bank_y without touching bank_i; reading $00/$01 returns the registers
  // with their upper four bits set.
  link.memory[b5 + base + 7] = 0xA9;  // LDA #$03
  link.memory[b5 + base + 8] = 0x03;
  link.memory[b5 + base + 9] = 0x85;  // STA $01
  link.memory[b5 + base + 10] = 0x01;
  link.memory[b5 + base + 11] = 0xA5;  // LDA $01
  link.memory[b5 + base + 12] = 0x01;
  link.memory[b5 + base + 13] = 0xA6;  // LDX $00
  link.memory[b5 + base + 14] = 0x00;
  cpu.jump(static_cast<std::uint16_t>(base + 7), 0xA9);
  for (int i = 0; i < 40 && cpu.X != 0xF5; ++i) {
    cpu.tick();
  }
  CHECK(cpu.bank_y() == 0x03);
  CHECK(cpu.bank_i() == 0x05);
  CHECK(cpu.A == 0xF3);
  CHECK(cpu.X == 0xF5);
}

TEST_CASE("6509: LDA/STA (zp),Y read and write bank_y, other opcodes bank_i", "[m6509]") {
  BankedLink link;
  M6502<BankedLink> cpu(link, M6502Variant::Nmos6509);
  // reset vector bank 15 -> $1000, set bank_i=2 and bank_y=4 via code at bank 2.
  for (int bank = 0; bank < 16; ++bank) {
    const std::uint32_t b = static_cast<std::uint32_t>(bank) << 16;
    link.memory[b + 0x0000] = 0;  // (before the bank registers are written, $00 is a normal read only once)
  }
  // Bank 15 code at $1000:
  //   LDA #$02; STA $00      -> bank_i = 2 (execution from bank 2's $1006? next fetch uses bank 2!)
  // so put the rest of the code in bank 2 at the matching addresses.
  link.memory[0xF0000 + 0x1000] = 0xA9;
  link.memory[0xF0000 + 0x1001] = 0x02;
  link.memory[0xF0000 + 0x1002] = 0x85;  // STA $00
  link.memory[0xF0000 + 0x1003] = 0x00;
  link.memory[0xF0000 + 0x1004] = 0xEA;  // NOP (in bank 2)
  const std::uint32_t b2 = 2u << 16;
  link.memory[b2 + 0x1004] = 0xEA;
  // In bank 2 at $1005: LDA #$04; STA $01; LDA #$40; STA $20; LDA ($20),Y; STA $30
  // (zero page $20/$21 lives in bank 2; bank_y = 4 points at bank 4's data)
  const std::uint16_t p = 0x1005;
  const std::array<std::uint8_t, 15> code{0xA9, 0x04, 0x85, 0x01, 0xA9, 0x40, 0x85, 0x20,
                                           0xA9, 0x00, 0x85, 0x21, 0xB1, 0x20, 0xEA};
  for (std::size_t i = 0; i < code.size(); ++i) {
    link.memory[b2 + p + i] = code[i];
  }
  link.memory[b2 + 0x20] = 0x40;
  link.memory[b2 + 0x21] = 0x00;
  link.memory[(4u << 16) + 0x0040 + 0x02] = 0x5A;  // Y=2? we'll set Y in the test below
  cpu.Y = 2;
  cpu.jump(0x1000, 0xA9);
  // execute until the LDA ($20),Y has loaded A
  for (int i = 0; i < 200 && cpu.A != 0x5A; ++i) {
    cpu.tick();
  }
  CHECK(cpu.bank_i() == 2);
  CHECK(cpu.bank_y() == 4);
  CHECK(cpu.A == 0x5A);
  CHECK(std::ranges::find(link.history, 0x40042u) != link.history.end());

  // STA ($20),Y writes bank_y, not bank_i.
  const std::uint32_t b2store = b2;
  link.memory[b2store + 0x1014] = 0x91;  // STA ($20),Y
  link.memory[b2store + 0x1015] = 0x20;
  cpu.jump(0x1014, 0x91);
  cpu.A = 0x77;
  cpu.Y = 3;
  for (int i = 0; i < 8; ++i) {
    cpu.tick();
  }
  CHECK(link.memory[(4u << 16) + 0x0043] == 0x77);
  CHECK(link.memory[b2 + 0x0043] == 0);
}

TEST_CASE("6509: a page crossing (zp),Y accesses bank_y for both reads", "[m6509]") {
  BankedLink link;
  M6502<BankedLink> cpu(link, M6502Variant::Nmos6509);
  link.memory[0xF0000 + 0x0000] = 0x00;
  link.memory[0xF0000 + 0x0001] = 0x00;
  link.memory[0xF0000 + 0x0002] = 0x00;
  // Put STA $01 (bank_y=1) at $2000 in bank 15, then LDA ($00),Y with pointer $00FF and Y=1 (crosses).
  link.memory[0xF0000 + 0x2000] = 0xA9;  // LDA #$01
  link.memory[0xF0000 + 0x2001] = 0x01;
  link.memory[0xF0000 + 0x2002] = 0x85;  // STA $01
  link.memory[0xF0000 + 0x2003] = 0x01;
  link.memory[0xF0000 + 0x2004] = 0xB1;  // LDA ($FF),Y
  link.memory[0xF0000 + 0x2005] = 0xFF;
  // The pointer is read through bank_i=15: [$FF]=0xFF, [$00] (bank 15 $0000 is the bank_i register?!)
  // Use $10/$11 for the pointer instead to avoid the bank registers.
  link.memory[0xF0000 + 0x10] = 0xFF;
  link.memory[0xF0000 + 0x11] = 0x00;
  link.memory[0xF0000 + 0x2005] = 0x10;
  link.memory[(1u << 16) + 0x0100] = 0x99;  // bank 1, address $0100
  link.memory[(1u << 16) + 0x0000] = 0x88;  // bank 1, $0000 (page-cross dummy address)
  cpu.Y = 1;
  cpu.jump(0x2000, 0xA9);
  for (int i = 0; i < 100 && cpu.A != 0x99; ++i) {
    cpu.tick();
  }
  CHECK(cpu.bank_y() == 1);
  CHECK(cpu.A == 0x99);
  CHECK(std::ranges::find(link.history, 0x10000u) != link.history.end());  // page-cross dummy read in bank_y
  CHECK(std::ranges::find(link.history, 0x10100u) != link.history.end());  // the real read in bank_y
}
