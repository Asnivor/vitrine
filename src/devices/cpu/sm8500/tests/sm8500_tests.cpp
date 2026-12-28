// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/sm8500/sm8500.h"
#include "devices/cpu/sm8500/sm8500_disassembler.h"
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

constexpr std::uint16_t kStart = 0x1020;

// 64K of RAM, with the file's registers beside it.
struct Board {
  using Cpu = vitrine::devices::Sm8500<Board>;

  Board(std::initializer_list<std::uint8_t> program) {
    std::ranges::copy(program, memory.begin() + kStart);
    cpu.reset();
    cpu.set_file(0x19, 0x40);
    cpu.set_sp(0x0400);
  }
  std::uint8_t sm8500_read(std::uint16_t address) { return memory[address]; }
  void sm8500_write(std::uint16_t address, std::uint8_t value) { memory[address] = value; }
  std::uint8_t sm8500_read_file(std::uint8_t index) { return registers[index]; }
  void sm8500_write_file(std::uint8_t index, std::uint8_t value) { registers[index] = value; }
  void sm8500_stop() { stopped = true; }

  int run(int steps) {
    int cycles = 0;
    for (int step = 0; step < steps; ++step) {
      cycles += cpu.step();
    }
    return cycles;
  }
  [[nodiscard]] unsigned word(std::size_t at) const { return static_cast<unsigned>(memory[at]) << 8 | memory[at + 1]; }
  [[nodiscard]] bool flag(Cpu::Flag which) const { return (cpu.ps1() & which) != 0; }

  std::array<std::uint8_t, 0x10000> memory{};
  std::array<std::uint8_t, 0x80> registers{};
  bool stopped = false;
  Cpu cpu{*this};
};

} // namespace

TEST_CASE("SM8500: sums and their flags", "[sm8500]") {
  Board board{0xC0, 0x7F, 0x51, 0x01, 0x00,              // mov r0, #7Fh; add r0, #1
              0xC0, 0x38, 0x51, 0x45, 0x00, 0x0C, 0x00}; // mov r0, #38h; add r0, #45h; da r0
  board.run(2);
  CHECK(board.memory[0] == 0x80);
  CHECK(board.flag(Board::Cpu::kOverflow));
  CHECK(board.flag(Board::Cpu::kSign));
  CHECK(board.flag(Board::Cpu::kHalf));
  CHECK_FALSE(board.flag(Board::Cpu::kCarry));
  board.run(3);
  CHECK(board.memory[0] == 0x83);
}

TEST_CASE("SM8500: products and quotients", "[sm8500]") {
  Board board{0x7C, 0x03, 0xE8, 0x5D, 0x07, 0x04, // movw rr4, #1000; div rr4, #7
              0xC5, 0xC8, 0x4D, 0x64, 0x04};      // mov r5, #200; mult rr4, #100
  board.run(2);
  CHECK(board.word(4) == 142);
  board.run(2);
  CHECK(board.word(4) == 20000);
}

TEST_CASE("SM8500: the stack, calls and pairs", "[sm8500]") {
  Board board{0x7A, 0x80, 0x01, 0x1E, 0x02, 0x1F, 0x06, // movw rr2, #8001h; pushw rr2; popw rr6
              0x49, 0x20, 0x00};                        // call 2000h
  board.memory[0x2000] = 0xF8;                          // ret
  board.run(2);
  CHECK(board.cpu.sp() == 0x03FE);
  CHECK(board.word(0x3FE) == 0x8001);
  board.run(1);
  CHECK(board.word(6) == 0x8001);
  board.run(1);
  CHECK(board.cpu.pc() == 0x2000);
  board.run(1);
  CHECK(board.cpu.pc() == kStart + 10);
  CHECK(board.cpu.sp() == 0x0400);
}

TEST_CASE("SM8500: the general registers lie where PS0 says", "[sm8500]") {
  Board board{0x2E, 0x08, 0xC0, 0x05}; // mov PS0, #8; mov r0, #5
  board.run(2);
  CHECK(board.memory[8] == 5);
  CHECK(board.memory[0] == 0);
}

TEST_CASE("SM8500: memory by its registers, forwards and backwards", "[sm8500]") {
  Board board{0x79, 0x20, 0x00, 0x38, 0x41, 0x38, 0xD1}; // movw rr8, #2000h; mov r0, (rr8)+; mov r2, -(rr8)
  board.memory[0x2000] = 0x66;
  board.run(2);
  CHECK(board.memory[0] == 0x66);
  CHECK(board.word(8) == 0x2001);
  board.run(1);
  CHECK(board.memory[2] == 0x66);
  CHECK(board.word(8) == 0x2000);
}

TEST_CASE("SM8500: bits and branches", "[sm8500]") {
  Board board{0xC1, 0x90, 0x5B, 0x01, 0x10, // mov r1, #90h; mov @r1, #10h
              0xA8, 0x90,                   // bset 90h, #0
              0x8C, 0x90, 0x01, 0xFF,       // bbs 90h, #4, past a nop
              0xC3, 0x03, 0x73, 0xFE};      // mov r3, #3; dbnz r3, itself
  board.run(4);
  CHECK(board.memory[0x90] == 0x11);
  CHECK(board.cpu.pc() == kStart + 11);
  board.run(4);
  CHECK(board.memory[3] == 0);
  CHECK(board.cpu.pc() == kStart + 15);
}

TEST_CASE("SM8500: an interrupt, and what isn't an instruction", "[sm8500]") {
  Board board{0xFD, 0xF1, 0xFF}; // ei; halt; nop
  board.memory[0x1002] = 0x30;
  board.memory[0x3000] = 0xF9; // iret
  board.run(2);
  CHECK(board.cpu.halted());
  CHECK(board.cpu.enabled());
  board.cpu.interrupt(0x1002);
  CHECK_FALSE(board.cpu.halted());
  CHECK_FALSE(board.cpu.enabled());
  CHECK(board.cpu.pc() == 0x3000);
  board.run(1);
  CHECK(board.cpu.pc() == kStart + 2);
  CHECK(board.cpu.enabled());
  Board stopping{0xF0};
  stopping.run(1);
  CHECK(stopping.stopped);
}

TEST_CASE("SM8500: a state gives everything back", "[sm8500]") {
  Board board{0xFD, 0xFC, 0x2E, 0x10, 0xF1}; // ei; setc; mov PS0, #10h; halt
  board.run(4);
  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  board.cpu.sync_state(writer);
  Board other{};
  auto reader = vitrine::emu::StateArchive::reader(saved);
  other.cpu.sync_state(reader);
  CHECK(other.cpu.halted());
  CHECK(other.cpu.pc() == board.cpu.pc());
  CHECK(other.cpu.sp() == board.cpu.sp());
  CHECK(other.cpu.ps0() == 0x10);
  CHECK(other.cpu.ps1() == board.cpu.ps1());
  CHECK(other.cpu.sys() == 0x40);
}

TEST_CASE("SM8500: the listing", "[sm8500]") {
  using vitrine::devices::sm8500_disassemble;
  CHECK(sm8500_disassemble(0x1020, {0xC0, 0x7F, 0, 0}).length == 2);
  CHECK(sm8500_disassemble(0x1020, {0x8C, 0x90, 0x01, 0}).length == 3);
  const auto store = sm8500_disassemble(0x1020, {0x3B, 0x98, 0x20, 0x04});
  CHECK(store.length == 4);
  CHECK(store.text.starts_with("movw"));
  CHECK(store.text.ends_with("rr10"));
  CHECK(sm8500_disassemble(0x1020, {0xF8, 0, 0, 0}).text == "ret");
}
