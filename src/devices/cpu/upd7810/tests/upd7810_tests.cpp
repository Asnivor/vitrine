// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/upd7810/upd7810.h"
#include "devices/cpu/upd7810/upd7810_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

struct Board {
  using Cpu = devices::Upd7810<Board>;
  std::array<std::uint8_t, 0x10000> memory{};
  std::array<std::uint8_t, Cpu::kPorts> pins{};
  std::array<std::uint8_t, Cpu::kPorts> driven{};
  std::vector<int> turned; // when port C was written
  int states = 0;
  Cpu cpu{*this};

  explicit Board(std::initializer_list<int> program) {
    cpu.reset();
    put(0, program);
  }
  void put(std::size_t at, std::initializer_list<int> bytes) {
    for (const int byte : bytes) {
      memory[at++] = static_cast<std::uint8_t>(byte);
    }
  }
  int run(int instructions) {
    const int before = states;
    for (int count = 0; count < instructions; ++count) {
      states += cpu.execute();
    }
    return states - before;
  }

  std::uint8_t read(std::uint16_t address) { return memory[address]; }
  void write(std::uint16_t address, std::uint8_t value) { memory[address] = value; }
  std::uint8_t read_port(Cpu::Port port) { return pins[port]; }
  void write_port(Cpu::Port port, std::uint8_t value) {
    driven[port] = value;
    if (port == Cpu::kPortC) {
      turned.push_back(states + cpu.offset());
    }
  }
};
using Cpu = Board::Cpu;

} // namespace

TEST_CASE("uPD7810: a skipped instruction is passed over whole, in its own time", "[upd7810]") {
  Board board({0x69, 0x12,       // MVI A,12
               0x77, 0x12,       // EQI A,12: skips
               0x40, 0x34, 0x12, // CALL 1234
               0x6A, 0x55});     // MVI B,55
  CHECK(board.run(2) == 14);
  CHECK(board.run(1) == 10);
  CHECK(board.run(1) == 7);
  CHECK(board.cpu.r[Cpu::B] == 0x55);
  CHECK(board.cpu.pc == 9);
}

TEST_CASE("uPD7810: the accumulator of 16 bits", "[upd7810]") {
  Board board({0x44, 0xFF, 0x12, // LXI EA,12FF
               0x14, 0x01, 0x00, // LXI B,0001
               0x74, 0xC5,       // DADD EA,B: 1300, with a half carry
               0x69, 0x10,       // MVI A,10
               0x6A, 0x20,       // MVI B,20
               0x48, 0x2E,       // MUL B: 0200
               0x6B, 0x07,       // MVI C,7
               0x48, 0x3F,       // DIV C: 73 (49h), 1 left
               0x70, 0x61,       // ESUB EA,A
               0x74, 0xBD});     // DLT EA,B
  board.run(3);
  CHECK(board.cpu.ea == 0x1300);
  CHECK((board.cpu.psw & (Cpu::kCarry | Cpu::kHalfCarry | Cpu::kZero)) == Cpu::kHalfCarry);
  CHECK(board.run(3) == 7 + 7 + 32);
  CHECK(board.cpu.ea == 0x0200);
  CHECK(board.run(2) == 7 + 59);
  CHECK(board.cpu.ea == 0x49);
  CHECK(board.cpu.r[Cpu::C] == 1);
  board.run(2);
  CHECK(board.cpu.ea == 0x39);
  CHECK((board.cpu.psw & Cpu::kSkip) != 0); // 0039 is less than 2001
}

TEST_CASE("uPD7810: loading and storing 16 bits by a pair", "[upd7810]") {
  Board board({0x34, 0x00, 0x20, // LXI H,2000
               0x48, 0x85,       // LDEAX H++
               0x48, 0x9F, 0x10, // STEAX H+10
               0xA7});           // DMOV EA,H
  board.put(0x2000, {0x34, 0x12});
  CHECK(board.run(3) == 10 + 14 + 20);
  CHECK(board.memory[0x2012] == 0x34);
  CHECK(board.memory[0x2013] == 0x12);
  board.run(1);
  CHECK(board.cpu.ea == 0x2002);
}

TEST_CASE("uPD7810: a timer turns its pin and interrupts", "[upd7810]") {
  Board board({0x04, 0x00, 0xFF, // LXI SP,FF00
               0x69, 0x00,       // MVI A,0
               0x4D, 0xD4,       // MOV MC,A
               0x69, 0x10,       // MVI A,10: an instruction between, so that it isn't skipped
               0x4D, 0xD1,       // MOV MCC,A
               0x69, 0x05,       //
               0x4D, 0xDA,       // MOV TM0,A
               0x64, 0x07, 0xFD, // MVI MKL,FD
               0xAA,             // EI
               0x64, 0x85, 0xE0, // MVI TMM,E0: the first timer by 4 states, its match turns the pin
               0xFF});           // JR to itself
  board.put(0x0008, {});
  board.memory[0x001A] = 0xFF;
  board.run(10);
  board.turned.clear();
  const int from = board.states;
  // The vector lies in the program here: the first interrupt goes to 0008, whatever is there.
  while (!board.cpu.interrupted()) {
    board.run(1);
  }
  REQUIRE(board.turned.size() == 1);
  CHECK(board.turned[0] == from + 20);
  CHECK((board.driven[Cpu::kPortC] & 0x10) != 0);
  CHECK(board.cpu.pc == 0x0008);
  CHECK(board.cpu.sp == 0xFEFD);
}

TEST_CASE("uPD7810: ports have inputs and outputs", "[upd7810]") {
  Board board({0x69, 0x0F,         // MVI A,0F
               0x4D, 0xD2,         // MOV MA,A
               0x64, 0x00, 0xA5,   // MVI PA,A5
               0x4C, 0xC0,         // MOV A,PA
               0x64, 0x18, 0x40}); // ORI PA,40
  board.pins[Cpu::kPortA] = 0x3C;
  board.run(3);
  CHECK(board.driven[Cpu::kPortA] == 0xAF);
  board.run(1);
  CHECK(board.cpu.r[Cpu::A] == 0xAC);
  board.run(1);
  CHECK(board.driven[Cpu::kPortA] == 0xEF);
}

TEST_CASE("uPD7810: STOP waits for /NMI", "[upd7810]") {
  Board board({0x04, 0x00, 0xFF, 0x00, 0x48, 0xBB});
  board.run(3);
  board.run(100);
  CHECK(board.cpu.pc == 6);
  board.cpu.set_nmi(false);
  board.run(1);
  CHECK(board.memory[0xFEFD] == 6);
}

TEST_CASE("uPD7810: the disassembler", "[upd7810]") {
  const auto text = [](std::initializer_list<int> bytes) {
    const std::vector<int> all(bytes);
    const auto line = devices::disassemble_upd7810(0x1000, [&all](std::uint16_t address) {
      const std::size_t at = address - 0x1000U;
      return static_cast<std::uint8_t>(at < all.size() ? all[at] : 0);
    });
    CHECK(line.length == static_cast<int>(all.size()));
    return line.text;
  };
  CHECK(text({0x44, 0x34, 0x12}) == "LXI  EA,1234");
  CHECK(text({0x48, 0x2E}) == "MUL  B");
  CHECK(text({0x48, 0x9F, 0x10}) == "STEAX H+10");
  CHECK(text({0x64, 0x85, 0xE0}) == "MVI  TMM,E0");
  CHECK(text({0x74, 0xBD}) == "DLT  EA,B");
  CHECK(text({0x48, 0x41}) == "SKIT FT0");
  CHECK(text({0xAC}) == "LDAX H+A");
  CHECK(text({0xFF}) == "JR   1000");
  CHECK(text({0x4D, 0xDA}) == "MOV  TM0,A");
}
