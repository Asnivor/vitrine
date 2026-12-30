// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The MC6805R2: its times, stack, interrupts, timer and converter. The instructions that it shares with the 68HC05 have
// their tests there too.

#include "devices/cpu/m6805/m6805_disassembler.h"
#include "devices/cpu/m6805/mc6805r2.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace {

struct Board {
  std::array<std::uint8_t, 4> pins{0xff, 0xff, 0xff, 0xff};
  std::array<std::uint8_t, 3> out{};
  int asked = -1;
  std::uint8_t mcu_port_in(int port) const { return pins[static_cast<std::size_t>(port)]; }
  void mcu_port_out(int port, std::uint8_t value, std::uint8_t /*driven*/) {
    out[static_cast<std::size_t>(port)] = value;
  }
  std::uint8_t mcu_analogue(int channel) {
    asked = channel;
    return static_cast<std::uint8_t>(0x10 * channel + 1);
  }
};
using Mcu = vitrine::devices::Mc6805r2<Board>;

constexpr std::size_t kCode = 0x800;

void put(std::vector<std::uint8_t>& rom, std::size_t address, std::initializer_list<int> bytes) {
  for (const int byte : bytes) {
    rom[address++] = static_cast<std::uint8_t>(byte);
  }
}
std::vector<std::uint8_t> program(std::initializer_list<int> code) {
  std::vector<std::uint8_t> rom(Mcu::kRomSize, 0x9d);
  put(rom, kCode, code);
  put(rom, 0xff8, {0x09, 0x00, 0x0a, 0x00, 0x0b, 0x00, 0x08, 0x00}); // the timer, the pin, SWI, reset
  return rom;
}
int run(Mcu& mcu, int instructions) {
  int cycles = 0;
  for (int i = 0; i < instructions; ++i) {
    cycles += mcu.step();
  }
  return cycles;
}

} // namespace

TEST_CASE("MC6805R2: the times of an HMOS part", "[m6805]") {
  Board board;
  // LDA #$12; STA $40; INC $40; JSR $0820; BSET 0,$40   /   $0820: LDX $40; RTS
  auto rom = program({0xa6, 0x12, 0xb7, 0x40, 0x3c, 0x40, 0xcd, 0x08, 0x20, 0x10, 0x40});
  put(rom, 0x820, {0xbe, 0x40, 0x81});
  Mcu mcu(board, rom);
  mcu.power_on();
  CHECK(run(mcu, 1) == 2);
  CHECK(run(mcu, 1) == 5);
  CHECK(run(mcu, 1) == 6);
  CHECK(run(mcu, 1) == 8);
  CHECK(mcu.sp() == 0x7d);
  CHECK(run(mcu, 2) == 4 + 6);
  CHECK(mcu.x() == 0x13);
  CHECK(mcu.sp() == 0x7f);
  CHECK(run(mcu, 1) == 7);
  CHECK(mcu.ram()[0] == 0x13);
}

TEST_CASE("MC6805R2: its pin interrupts by a falling edge, once", "[m6805]") {
  Board board;
  auto rom = program({0x9a, 0x20, 0xfe}); // CLI; BRA *
  put(rom, 0xa00, {0x3c, 0x40, 0x80});    // INC $40; RTI
  Mcu mcu(board, rom);
  mcu.power_on();
  run(mcu, 3);
  mcu.set_interrupt(false);
  CHECK(run(mcu, 1) == Mcu::kInterruptCycles);
  CHECK(mcu.interrupted());
  CHECK(mcu.pc() == 0xa00);
  run(mcu, 12);
  CHECK(mcu.ram()[0] == 1);
  mcu.set_interrupt(true);
  mcu.set_interrupt(false);
  run(mcu, 12);
  CHECK(mcu.ram()[0] == 2);
}

TEST_CASE("MC6805R2: the timer after 128 cycles for each of its counts", "[m6805]") {
  Board board;
  // LDA #3; STA $08; LDA #$08; STA $09; CLI; BRA *   /   $0900: LDA #$40; STA $09; INC $40; RTI
  auto rom = program({0xa6, 0x03, 0xb7, 0x08, 0xa6, 0x08, 0xb7, 0x09, 0x9a, 0x20, 0xfe});
  put(rom, 0x900, {0xa6, 0x40, 0xb7, 0x09, 0x3c, 0x40, 0x80});
  Mcu mcu(board, rom);
  mcu.power_on();
  run(mcu, 4);
  int cycles = 0;
  while (!mcu.interrupted()) {
    cycles += mcu.step();
    REQUIRE(cycles < 1000);
  }
  CHECK(cycles >= 3 * 128);
  CHECK(cycles < 3 * 128 + 20);
  run(mcu, 40);
  CHECK(mcu.ram()[0] == 1);
}

TEST_CASE("MC6805R2: the converter takes 30 cycles", "[m6805]") {
  Board board;
  // LDA #2; STA $0E; LDA $0E; NOP by 12; LDX $0E; LDA $0F
  Mcu mcu(board, program({0xa6, 0x02, 0xb7, 0x0e, 0xb6, 0x0e, 0x9d, 0x9d, 0x9d, 0x9d, 0x9d, 0x9d, 0x9d,
                          0x9d, 0x9d, 0x9d, 0x9d, 0x9d, 0x9d, 0x9d, 0x9d, 0xbe, 0x0e, 0xb6, 0x0f}));
  mcu.power_on();
  run(mcu, 3);
  CHECK(mcu.a() == 0x7a);
  run(mcu, 16);
  CHECK(mcu.x() == 0xfa);
  CHECK(board.asked == 2);
  run(mcu, 1);
  CHECK(mcu.a() == 0x21);
}

TEST_CASE("6805: instructions as text", "[m6805]") {
  const std::vector<std::uint8_t> code = {0x07, 0x41, 0xfd, 0xa6, 0x12, 0x6c, 0x05,
                                          0xd7, 0x01, 0x23, 0xad, 0x10, 0x81, 0x41};
  const auto text = [&](std::uint16_t address, int length) {
    const auto instruction = vitrine::devices::disassemble_m6805(
        address, [&](std::uint16_t place) { return place < code.size() ? code[place] : std::uint8_t{0}; });
    CHECK(instruction.length == length);
    return instruction.text;
  };
  CHECK(text(0, 3) == "BRCLR 3,41,0000");
  CHECK(text(3, 2) == "LDA  #12");
  CHECK(text(5, 2) == "INC  05,X");
  CHECK(text(7, 3) == "STA  0123,X");
  CHECK(text(10, 2) == "BSR  001C");
  CHECK(text(12, 1) == "RTS");
  CHECK(text(13, 1) == "ILLEGAL");
}
