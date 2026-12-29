// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/tlcs900h/tlcs900h.h"
#include "devices/cpu/tlcs900h/tlcs900h_disassembler.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace {

using vitrine::devices::kTlcs900Longest;
using vitrine::devices::tlcs900_disassemble;
using vitrine::devices::Tlcs900Access;

constexpr std::uint32_t kStart = 0x1000;
constexpr unsigned kXwa = 0xE0, kXbc = 0xE4, kXde = 0xE8, kXhl = 0xEC, kXiz = 0xF8, kXsp = 0xFC;
constexpr unsigned kCarry = 0x01, kSubtracted = 0x02, kOverflow = 0x04, kHalf = 0x10, kZero = 0x40, kSign = 0x80;

// 64K again and again, sixteen bits wide without waits.
struct Board {
  using Cpu = vitrine::devices::Tlcs900h<Board>;

  explicit Board(std::initializer_list<std::uint8_t> program) {
    std::ranges::copy(program, memory.begin() + kStart);
    cpu.power_on(kStart);
    cpu.set_reg(kXsp, 0x8000);
  }

  Tlcs900Access tlcs900_access(std::uint32_t /*address*/) const { return {wide, 2}; }
  std::uint8_t tlcs900_read(std::uint32_t address) { return memory[address & 0xFFFF]; }
  void tlcs900_write(std::uint32_t address, std::uint8_t value) { memory[address & 0xFFFF] = value; }
  void tlcs900_step(int by) { clocks += by; }

  void run(int steps) {
    for (int step = 0; step < steps; ++step) {
      cpu.step();
    }
  }
  [[nodiscard]] unsigned flags() const { return cpu.sr() & 0xFFU; }
  [[nodiscard]] unsigned word(std::size_t at) const { return memory[at] | static_cast<unsigned>(memory[at + 1]) << 8; }

  std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(0x10000);
  Cpu cpu{*this};
  bool wide = true;
  int clocks = 0;
};

std::string listed(std::initializer_list<std::uint8_t> bytes) {
  std::array<std::uint8_t, kTlcs900Longest> code{};
  std::ranges::copy(bytes, code.begin());
  const auto text = tlcs900_disassemble(kStart, code);
  CHECK(text.length == static_cast<int>(bytes.size()));
  return text.text;
}

} // namespace

TEST_CASE("TLCS-900/H: sums and their flags", "[tlcs900h]") {
  // LD A,7Fh; ADD A,1; ADC A,80h; SUB A,1
  Board board({0x21, 0x7F, 0xC9, 0xC8, 0x01, 0xC9, 0xC9, 0x80, 0xC9, 0xCA, 0x01});
  board.run(2);
  CHECK((board.cpu.reg(kXwa) & 0xFF) == 0x80);
  CHECK(board.flags() == (kSign | kHalf | kOverflow));
  board.run(1);
  CHECK((board.cpu.reg(kXwa) & 0xFF) == 0);
  CHECK(board.flags() == (kZero | kOverflow | kCarry));
  board.run(1);
  CHECK(board.flags() == (kSign | kHalf | kSubtracted | kCarry));
}

TEST_CASE("TLCS-900/H: the banks of registers and their parts", "[tlcs900h]") {
  // LD XWA,12345678h; INCF; LD WA,1111h; DECF; LD (RA1),5; LD QWA,9
  Board board({0x40, 0x78, 0x56, 0x34, 0x12, 0x0C, 0x30, 0x11, 0x11, 0x0D, 0xC7, 0x10, 0x03, 0x05, 0xD7, 0xE2, 0x03,
               0x09, 0x00});
  board.run(2);
  CHECK(board.cpu.reg(kXwa) == 0);
  CHECK(board.cpu.reg(0xD0) == 0x12345678); // the bank before
  board.run(2);
  CHECK(board.cpu.reg(kXwa) == 0x12345678);
  CHECK(board.cpu.reg(0x10) == 0x1111);
  board.run(2);
  CHECK(board.cpu.reg(0x10) == 0x1105);
  CHECK(board.cpu.reg(kXwa) == 0x00095678);
}

TEST_CASE("TLCS-900/H: a pointer that moves by the operand's size", "[tlcs900h]") {
  // LD (XHL+),A; LD (XHL+),WA; LD (-XHL),XWA
  Board board({0xF5, 0xEC, 0x41, 0xF5, 0xED, 0x50, 0xF4, 0xEE, 0x60});
  board.cpu.set_reg(kXhl, 0x4000);
  board.cpu.set_reg(kXwa, 0xA1B2C3D4);
  board.run(2);
  CHECK(board.cpu.reg(kXhl) == 0x4003);
  CHECK(board.memory[0x4000] == 0xD4);
  CHECK(board.word(0x4001) == 0xC3D4);
  board.run(1);
  CHECK(board.cpu.reg(kXhl) == 0x3FFF);
  CHECK(board.word(0x4001) == 0xA1B2);
}

TEST_CASE("TLCS-900/H: products and quotients", "[tlcs900h]") {
  SECTION("MULS XWA,BC") {
    Board board({0xD9, 0x48});
    board.cpu.set_reg(kXwa, 0xFFFD); // -3
    board.cpu.set_reg(kXbc, 1000);
    board.run(1);
    CHECK(board.cpu.reg(kXwa) == 0xFFFFF448);
  }
  SECTION("DIV WA,C") {
    Board board({0xCB, 0x51});
    board.cpu.set_reg(kXwa, 1000);
    board.cpu.set_reg(kXbc, 7);
    board.run(1);
    CHECK(board.cpu.reg(kXwa) == (6U << 8 | 142));
    CHECK((board.flags() & kOverflow) == 0);
  }
  SECTION("DIV WA,C, which doesn't fit") {
    Board board({0xCB, 0x51});
    board.cpu.set_reg(kXwa, 0x1234);
    board.cpu.set_reg(kXbc, 4); // 48Dh times
    board.run(1);
    CHECK((board.flags() & kOverflow) != 0);
    CHECK((board.cpu.reg(kXwa) & 0xFF) == ((0x1FF - (0x1234 - 0x800) / 0xFC) & 0xFF));
  }
  SECTION("DIVS XWA,BC") {
    Board board({0xD9, 0x58});
    board.cpu.set_reg(kXwa, 0xFFFFFF9C); // -100
    board.cpu.set_reg(kXbc, 7);
    board.run(1);
    CHECK(board.cpu.reg(kXwa) == 0xFFFEFFF2); // -14, and -2 left
    CHECK((board.flags() & kOverflow) == 0);
  }
  SECTION("by nought") {
    Board board({0xCB, 0x51});
    board.cpu.set_reg(kXwa, 0x1234);
    board.run(1);
    CHECK((board.flags() & kOverflow) != 0);
    CHECK(board.cpu.reg(kXwa) == 0x34ED);
  }
}

TEST_CASE("TLCS-900/H: decimal digits, shifts and single bits", "[tlcs900h]") {
  // LD A,38h; ADD A,45h; DAA A; SLA 4,A; TSET 7,(6000h); LDCF 7,(6000h); STCF 0,A
  Board board({0x21, 0x38, 0xC9, 0xC8, 0x45, 0xC9, 0x10, 0xC9, 0xEC, 0x04, 0xF1,
               0x00, 0x60, 0xAF, 0xF1, 0x00, 0x60, 0x9F, 0xC9, 0x24, 0x00});
  board.run(3);
  CHECK((board.cpu.reg(kXwa) & 0xFF) == 0x83);
  board.run(1);
  CHECK((board.cpu.reg(kXwa) & 0xFF) == 0x30);
  CHECK((board.flags() & kCarry) == 0);
  board.run(1);
  CHECK((board.flags() & kZero) != 0);
  CHECK(board.memory[0x6000] == 0x80);
  board.run(2);
  CHECK((board.cpu.reg(kXwa) & 0xFF) == 0x31);
}

TEST_CASE("TLCS-900/H: counting round a buffer", "[tlcs900h]") {
  // MINC4 32,BC; MDEC4 32,BC
  Board board({0xD9, 0x3A, 0x1C, 0x00, 0xD9, 0x3E, 0x1C, 0x00});
  board.cpu.set_reg(kXbc, 0x405C);
  board.run(1);
  CHECK(board.cpu.reg(kXbc) == 0x4040);
  board.run(1);
  CHECK(board.cpu.reg(kXbc) == 0x405C);
}

TEST_CASE("TLCS-900/H: blocks", "[tlcs900h]") {
  // LDIRW; CPIR A,(XHL)
  Board board({0x93, 0x11, 0x83, 0x15});
  for (std::size_t index = 0; index < 8; ++index) {
    board.memory[0x4000 + index] = static_cast<std::uint8_t>(index + 1);
  }
  board.cpu.set_reg(kXhl, 0x4000);
  board.cpu.set_reg(kXde, 0x5000);
  board.cpu.set_reg(kXbc, 4);
  board.run(1); // a pass a step, and the instruction's address until the last
  CHECK_FALSE(board.cpu.at_instruction());
  CHECK(board.cpu.pc() == kStart);
  board.run(3);
  CHECK(board.cpu.at_instruction());
  CHECK(board.cpu.pc() == kStart + 2);
  CHECK(std::equal(board.memory.begin() + 0x4000, board.memory.begin() + 0x4008, board.memory.begin() + 0x5000));
  CHECK(board.cpu.reg(kXde) == 0x5008);
  CHECK((board.flags() & kOverflow) == 0);
  board.cpu.set_reg(kXhl, 0x5000);
  board.cpu.set_reg(kXbc, 8);
  board.cpu.set_reg(kXwa, 3);
  board.run(3);
  CHECK(board.cpu.reg(kXhl) == 0x5003);
  CHECK(board.cpu.reg(kXbc) == 5);
  CHECK((board.flags() & (kZero | kOverflow)) == (kZero | kOverflow));
}

TEST_CASE("TLCS-900/H: an interrupt between two passes", "[tlcs900h]") {
  Board board({0x83, 0x11}); // LDIR
  board.cpu.set_reg(kXhl, 0x4000);
  board.cpu.set_reg(kXde, 0x5000);
  board.cpu.set_reg(kXbc, 3);
  board.cpu.set_reg(kXsp, 0x8000);
  board.memory[0xFF2D] = 0x30;
  board.memory[0x3000] = 0x07; // RETI
  board.run(1);
  board.cpu.interrupt(0x2C);
  CHECK(board.cpu.at_instruction());
  board.run(1);
  CHECK(board.cpu.pc() == kStart);
  CHECK(board.cpu.reg(kXbc) == 2);
  board.run(2);
  CHECK(board.cpu.reg(kXbc) == 0);
  CHECK(board.cpu.pc() == kStart + 2);
}

TEST_CASE("TLCS-900/H: calls, frames and interrupts", "[tlcs900h]") {
  // 1000 CALL 2000h; 2000 LINK XIZ,-8; UNLK XIZ; RET
  Board board({0x1C, 0x00, 0x20});
  std::ranges::copy(std::initializer_list<std::uint8_t>{0xEE, 0x0C, 0xF8, 0xFF, 0xEE, 0x0D, 0x0E},
                    board.memory.begin() + 0x2000);
  board.cpu.set_reg(kXiz, 0x1234);
  board.run(2);
  CHECK(board.cpu.reg(kXiz) == 0x7FF8);
  CHECK(board.cpu.reg(kXsp) == 0x7FF0);
  board.run(2);
  CHECK(board.cpu.pc() == 0x1003);
  CHECK(board.cpu.reg(kXiz) == 0x1234);
  CHECK(board.cpu.reg(kXsp) == 0x8000);

  board.memory[0xFF2C] = 0x00;
  board.memory[0xFF2D] = 0x30;
  board.memory[0x3000] = 0x07; // RETI
  board.cpu.set_mask(2);
  board.cpu.interrupt(0x2C);
  CHECK(board.cpu.pc() == 0x3000);
  board.cpu.set_mask(5);
  board.run(1);
  CHECK(board.cpu.pc() == 0x1003);
  CHECK(board.cpu.mask() == 2);
}

TEST_CASE("TLCS-900/H: a channel moves bytes to one place", "[tlcs900h]") {
  // LD XWA,..; LDC DMAS0,XWA and so on: from 4000h to 5000h, 2 words, the source going up
  Board board({0x40, 0x00, 0x40, 0x00, 0x00, 0xE8, 0x2E, 0x00, 0x40, 0x00, 0x50, 0x00,
               0x00, 0xE8, 0x2E, 0x10, 0x40, 0x02, 0x00, 0x09, 0x00, 0xE8, 0x2E, 0x20});
  board.memory[0x4002] = 0x77;
  board.run(6);
  CHECK_FALSE(board.cpu.transfer(0));
  CHECK(board.cpu.transfer(0));
  CHECK(board.word(0x5000) == 0x77);
}

TEST_CASE("TLCS-900/H: the queue hides the fetching", "[tlcs900h]") {
  Board board({});
  board.run(100);           // NOP takes four clocks, and two of them come with one fetch
  board.cpu.set_pc(kStart); // what is left goes by before a jump
  CHECK(board.clocks > 380);
  CHECK(board.clocks < 420);
}

TEST_CASE("TLCS-900/H: the listing", "[tlcs900h]") {
  CHECK(listed({0x21, 0x7F}) == "ld a, 7Fh");
  CHECK(listed({0xC7, 0x10, 0x03, 0x05}) == "ld ra1, 05h");
  CHECK(listed({0xD7, 0xE2, 0x03, 0x05, 0x00}) == "ld qwa, 0005h");
  CHECK(listed({0xF5, 0xEC, 0x41}) == "ld (xhl+), a");
  CHECK(listed({0xD3, 0xF1, 0x34, 0x12, 0x21}) == "ld bc, (xix+1234h)");
  CHECK(listed({0xC3, 0x03, 0xF4, 0xEC, 0x21}) == "ld a, (xiy+l)");
  CHECK(listed({0xD1, 0x09, 0x80, 0x3F, 0x05, 0x00}) == "cpw (8009h), 0005h");
  CHECK(listed({0xCB, 0x51}) == "div wa, c");
  CHECK(listed({0x93, 0x11}) == "ldirw (xde), (xhl)");
  CHECK(listed({0xD9, 0x3A, 0x1C, 0x00}) == "minc4 32, bc");
  CHECK(listed({0x6E, 0xFE}) == "jr nz, 001000h");
  CHECK(listed({0x1D, 0x34, 0x12, 0xFF}) == "call FF1234h");
  CHECK(listed({0xB3, 0xDF}) == "jp nc, xhl");
  CHECK(listed({0xB0, 0xF6}) == "ret z");
  CHECK(listed({0xF3, 0x13, 0xFC, 0xFF, 0x33}) == "ldar xhl, 001000h");
  CHECK(listed({0xC9, 0x2F, 0x26}) == "ldc a, dmam1");
  CHECK(listed({0xB3, 0xCB}) == "bit 3, (xhl)");
  CHECK(listed({0x1F}) == "db 1Fh");
}

TEST_CASE("TLCS-900/H: a state in the middle", "[tlcs900h]") {
  using vitrine::emu::StateArchive;
  Board board({0x40, 0x78, 0x56, 0x34, 0x12, 0x0C, 0xC8, 0x61});
  board.run(2);
  std::vector<std::byte> saved;
  {
    auto archive = StateArchive::writer(saved);
    board.cpu.sync_state(archive);
  }
  board.run(1);
  const auto after = board.cpu.reg(kXwa);
  board.run(3);
  auto archive = StateArchive::reader(saved);
  board.cpu.sync_state(archive);
  board.run(1);
  CHECK(board.cpu.reg(kXwa) == after);
}
